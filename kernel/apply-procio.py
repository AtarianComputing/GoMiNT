#!/usr/bin/env python3
"""Kernel change for GoMiNT's Task Manager (FreeMiNT sys/): bytes each
process read and wrote, so the Task Manager can show disk and network use
per process.
  - struct proc gets io_rdisk, io_wdisk, io_rnet, io_wnet after its
    kernel stack, so no older field moves (modules keep working); fork
    starts them at 0.
  - Fread/Fwrite count files on real drives (the same test as the
    /kern/stat "file" line of apply-kstat.py, which must go first) and
    sockets; Fsendto/Fsendmsg/Frecvfrom/Frecvmsg count sockets.
  - New /kern/<pid>/io, as in Linux:
      read_bytes: N  write_bytes: N  net_rx_bytes: N  net_tx_bytes: N
Usage: apply-procio.py <freemint tree>"""
import sys, os
root = os.path.join(sys.argv[1], 'sys')
def patch(name, pairs):
    p = os.path.join(root, name)
    s = open(p, encoding='latin-1', newline='').read()
    for old, new in pairs:
        if new in s:
            continue                    # already applied
        assert s.count(old) == 1, (name, old[:60], s.count(old))
        s = s.replace(old, new)
    open(p, 'w', encoding='latin-1', newline='').write(s)
    print('patched', name)
patch('mint/proc.h', [("""	ulong	stack_magic;		/* to detect stack overflows	*/
	char	stack[STKSIZE+4];	/* stack for system calls	*/
};""", """	ulong	stack_magic;		/* to detect stack overflows	*/
	char	stack[STKSIZE+4];	/* stack for system calls	*/

	/* bytes this process read and wrote, see /kern/<pid>/io; after
	 * the stack so that no older field moves
	 */
	ulong	io_rdisk;		/**< read from files on drives	*/
	ulong	io_wdisk;		/**< written to files on drives	*/
	ulong	io_rnet;		/**< received through sockets	*/
	ulong	io_wnet;		/**< sent through sockets	*/
};""")])

patch('k_fork.c', [("""	p2->stack_magic = STACK_MAGIC;
	p2->alarmtim = 0;""", """	p2->stack_magic = STACK_MAGIC;
	p2->io_rdisk = p2->io_wdisk = p2->io_rnet = p2->io_wnet = 0;
	p2->alarmtim = 0;""")])

patch('dosfile.c', [("""	r = xdd_read (f, buf, count);
	if (r > 0 && FILE_STAT_DRIVE (f))
	{
		file_stat_rreq++;
		file_stat_rbytes += r;
	}
	return r;""", """	r = xdd_read (f, buf, count);
	if (r > 0 && FILE_STAT_DRIVE (f))
	{
		file_stat_rreq++;
		file_stat_rbytes += r;
		get_curproc()->io_rdisk += r;
	}
	else if (r > 0 && (f->dev == &sockdev || (FILE_ON_DRIVE (f) && file_on_netfs (f))))
		get_curproc()->io_rnet += r;
	return r;"""), ("""		r = xdd_write (f, buf, count);
		if (r > 0 && FILE_STAT_DRIVE (f))
		{
			file_stat_wreq++;
			file_stat_wbytes += r;
		}""", """		r = xdd_write (f, buf, count);
		if (r > 0 && FILE_STAT_DRIVE (f))
		{
			file_stat_wreq++;
			file_stat_wbytes += r;
			get_curproc()->io_wdisk += r;
		}
		else if (r > 0 && (f->dev == &sockdev || (FILE_ON_DRIVE (f) && file_on_netfs (f))))
			get_curproc()->io_wnet += r;""")])

patch('ipc_socket.c', [
("""	so = (struct socket *) fp->devinfo;
	if (so->state == SS_VIRGIN)
		return EINVAL;
	
	return (*so->ops->send)(so, iov, 1, fp->flags & O_NDELAY, flags, addr, addrlen);""",
"""	so = (struct socket *) fp->devinfo;
	if (so->state == SS_VIRGIN)
		return EINVAL;
	
	r = (*so->ops->send)(so, iov, 1, fp->flags & O_NDELAY, flags, addr, addrlen);
	if (r > 0)
		p->io_wnet += r;
	return r;"""),
("""	return (*so->ops->send)(so, msg->msg_iov, msg->msg_iovlen,
				fp->flags & O_NDELAY, flags,
				msg->msg_name, msg->msg_namelen);""",
"""	r = (*so->ops->send)(so, msg->msg_iov, msg->msg_iovlen,
				fp->flags & O_NDELAY, flags,
				msg->msg_name, msg->msg_namelen);
	if (r > 0)
		p->io_wnet += r;
	return r;"""),
("""	r = (*so->ops->recv)(so, iov, 1, fp->flags & O_NDELAY, flags, addr, &addrlen16);
	""", """	r = (*so->ops->recv)(so, iov, 1, fp->flags & O_NDELAY, flags, addr, &addrlen16);
	if (r > 0)
		p->io_rnet += r;
	"""),
("""				msg->msg_name, &namelen);
	msg->msg_namelen = namelen;
	return r;""", """				msg->msg_name, &namelen);
	msg->msg_namelen = namelen;
	if (r > 0)
		p->io_rnet += r;
	return r;""")])

patch('kernget.h', [("long kern_procdir_get_statm     (SIZEBUF **buffer,	 const struct proc *p);",
 "long kern_procdir_get_statm     (SIZEBUF **buffer,	 const struct proc *p);\nlong kern_procdir_get_io	(SIZEBUF **buffer, const struct proc *p);")])

patch('kernget.c', [("""/**
 * This one gets information about the used pages of the process.""",
"""/* bytes the process read and wrote: files on drives and sockets */
long
kern_procdir_get_io (SIZEBUF **buffer, const struct proc *p)
{
	SIZEBUF *info;
	ulong len = 128;

	info = kmalloc (sizeof (*info) + len);
	if (!info)
		return ENOMEM;

	info->len = ksprintf (info->buf, len,
				"read_bytes: %lu\\n"
				"write_bytes: %lu\\n"
				"net_rx_bytes: %lu\\n"
				"net_tx_bytes: %lu\\n",
				p->io_rdisk, p->io_wdisk, p->io_rnet, p->io_wnet);

	*buffer = info;
	return 0;
}

/**
 * This one gets information about the used pages of the process.""")])

patch('kernfs.c', [("""# define PROCDIR_FNAME		0x0e
""", """# define PROCDIR_FNAME		0x0e
# define PROCDIR_IO		0x0f
"""), ("""	{ PROCDIR_FNAME,	S_IFREG | 0444,	"fname",	kern_procdir_get_fname	},
""", """	{ PROCDIR_FNAME,	S_IFREG | 0444,	"fname",	kern_procdir_get_fname	},
	{ PROCDIR_IO,		S_IFREG | 0444,	"io",		kern_procdir_get_io	},
""")])

