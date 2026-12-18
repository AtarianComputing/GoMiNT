#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Kernel change for GoMiNT's tray meters (FreeMiNT sys/):
  - /kern/stat mixed units (process times in ms, jiffies in 5 ms) and
    had no real idle time.  Now usr/sys are the times of every process but
    pid 0, and idle is the time of pid 0 (the kernel's idle loop), all in
    jiffies.  The 5 ms timer in arch/intr.S charges p->usrtime/systime
    (despite their "XXX unused" comments; _usrtime/_systime stay 0).
  - New lines in /kern/stat, each "reads KB-read writes KB-written":
      disk  through the block cache's rwabs wrappers (FAT, ext2 on real disks)
      file  Fread/Fwrite on files of real drives, any filesystem (hostfs too)
            (network filesystems such as NFS are left out)
Usage: apply-kstat.py <freemint tree>"""
import sys, os

root = sys.argv[1]

def patch(rel, pairs):
    fn = os.path.join(root, rel)
    s = open(fn, encoding='latin-1').read()
    for old, new in pairs:
        if new in s:
            continue                    # already applied
        assert s.count(old) == 1, (rel, old[:70], s.count(old))
        s = s.replace(old, new, 1)
    open(fn, 'w', encoding='latin-1', newline='\n').write(s)
    print('patched', rel)

# ---- block_IO.c: count disk traffic -------------------------------------
counter = '''/* BEGIN rwabs wrapper */

/* disk traffic, reported in /kern/stat */
ulong bio_stat_rreq, bio_stat_wreq, bio_stat_rkb, bio_stat_wkb;

static void
bio_account (ushort rw, ulong size)
{
	if (rw & 1)
	{
		bio_stat_wreq++;
		bio_stat_wkb += size >> 10;
	}
	else
	{
		bio_stat_rreq++;
		bio_stat_rkb += size >> 10;
	}
}
'''
pairs = [('/* BEGIN rwabs wrapper */\n', counter)]
fn = os.path.join(root, 'sys/block_IO.c')
s = open(fn, encoding='latin-1').read()
if 'bio_account (rw, size);' not in s:
    s = s.replace('/* BEGIN rwabs wrapper */\n', counter, 1)
    n = s.count('\tadd_blkdev_randomness (di->drv);\n')
    assert n == 3, n
    s = s.replace('\tadd_blkdev_randomness (di->drv);\n',
                  '\tadd_blkdev_randomness (di->drv);\n\tbio_account (rw, size);\n')
    open(fn, 'w', encoding='latin-1', newline='\n').write(s)
    print('patched sys/block_IO.c')

# ---- dosfile.c: count Fread/Fwrite on files of real drives ---------------
# (catches every filesystem, hostfs and ramdisks included, which never go
#  through the block cache; ttys, pipes, sockets, /dev and u:\kern are left out)
patch('sys/dosfile.c', [
    ('# include "mint/asm.h"\n', '# include "mint/asm.h"\n# include "mint/dcntl.h"\n'),
    ('''long _cdecl
sys_f_read (short fd, long count, void *buf)
{''', '''/* file traffic on real drives, reported in /kern/stat */
ulong file_stat_rreq, file_stat_wreq, file_stat_rbytes, file_stat_wbytes;

/* network filesystems (NFS) carry their file traffic over the network:
 * ask each filesystem once and keep the answer */
static FILESYS *netfs_fs[8];
static char netfs_is[8];
static short netfs_n;

static int
file_on_netfs (FILEPTR *f)
{
	FILESYS *fs = f->fc.fs;
	struct fs_info info;
	short i;

	if (!fs)
		return 0;
	for (i = 0; i < netfs_n; i++)
		if (netfs_fs[i] == fs)
			return netfs_is[i];

	info.type = 0;
	info.type_asc[0] = '\\0';
	if (xfs_fscntl (fs, &f->fc, "", FS_INFO, (long) &info) < 0)
	{
		info.type = 0;
		info.type_asc[0] = '\\0';
	}
	info.type_asc[sizeof (info.type_asc) - 1] = '\\0';
	i = (info.type & 0xffff0000L) == _MAJOR_NFS || strstr (info.type_asc, "network");

	if (netfs_n < 8)
	{
		netfs_fs[netfs_n] = fs;
		netfs_is[netfs_n++] = i;
	}
	return i;
}

# define FILE_ON_DRIVE(f)	((f)->dev != &sockdev && (f)->fc.dev < NUM_DRIVES && (f)->fc.dev != UNIDRV)
# define FILE_STAT_DRIVE(f)	(FILE_ON_DRIVE (f) && !file_on_netfs (f))

long _cdecl
sys_f_read (short fd, long count, void *buf)
{'''),
    ('''	TRACELOW (("Fread: %ld bytes from handle %d to %p", count, fd, buf));
	return xdd_read (f, buf, count);
''', '''	TRACELOW (("Fread: %ld bytes from handle %d to %p", count, fd, buf));
	r = xdd_read (f, buf, count);
	if (r > 0 && FILE_STAT_DRIVE (f))
	{
		file_stat_rreq++;
		file_stat_rbytes += r;
	}
	return r;
'''),
    ('''		TRACELOW (("Fwrite: %ld bytes to handle %d", count, fd));
		r = xdd_write (f, buf, count);
''', '''		TRACELOW (("Fwrite: %ld bytes to handle %d", count, fd));
		r = xdd_write (f, buf, count);
		if (r > 0 && FILE_STAT_DRIVE (f))
		{
			file_stat_wreq++;
			file_stat_wbytes += r;
		}
'''),
])

# ---- kernget.c: real CPU times, idle, disk -----------------------------
patch('sys/kernget.c', [
    ('''kern_get_stat (SIZEBUF **buffer, const struct proc *p)
{
	SIZEBUF *info;
	ulong len = 64;
	ulong all_systime = 0, all_usrtime = 0, all_nice = 0;
''', '''kern_get_stat (SIZEBUF **buffer, const struct proc *p)
{
	extern ulong bio_stat_rreq, bio_stat_wreq, bio_stat_rkb, bio_stat_wkb;
	extern ulong file_stat_rreq, file_stat_wreq, file_stat_rbytes, file_stat_wbytes;
	SIZEBUF *info;
	ulong len = 200;
	ulong all_systime = 0, all_usrtime = 0, all_nice = 0, idle;
'''),
    ('''		if (p->pid)
		{
			all_systime += p->systime;
			all_usrtime += p->usrtime;
		}
	}

# define cpus 1L

	info->len = ksprintf (info->buf, len, "cpu \\t%9lu %9lu %9lu %9lu\\n",
		              all_usrtime,
			      all_nice,
			      all_systime,
			      jiffies * cpus - (all_usrtime + all_nice + all_systime));
''', '''		if (p->pid)
		{
			all_systime += p->systime;
			all_usrtime += p->usrtime;
		}
	}

	/* pid 0 only runs when nothing else can: its time is idle time.
	 * The 5 ms timer (arch/intr.S) adds 5 to curproc->usrtime or
	 * ->systime, so these are ms; report jiffies (5 ms). */
	idle = rootproc->systime + rootproc->usrtime;

	info->len = ksprintf (info->buf, len,
			      "cpu \\t%9lu %9lu %9lu %9lu\\n"
			      "disk\\t%9lu %9lu %9lu %9lu\\n"
			      "file\\t%9lu %9lu %9lu %9lu\\n",
			      all_usrtime / 5,
			      all_nice,
			      all_systime / 5,
			      idle / 5,
			      bio_stat_rreq, bio_stat_rkb,
			      bio_stat_wreq, bio_stat_wkb,
			      file_stat_rreq, file_stat_rbytes >> 10,
			      file_stat_wreq, file_stat_wbytes >> 10);
'''),
])
