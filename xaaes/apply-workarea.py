#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""XaAES change for GoMiNT: a program can set the desktop work area.

  wind_set(0, WF_WORKXYWH, x, y, w, h)    the desktop work area becomes that
                                          rectangle (within the area below
                                          the menu bar)
  wind_set(0, WF_WORKXYWH, -1, -1, -1, -1) gives it back

The program quitting gives it back too.  wind_get(0, WF_WORKXYWH) returns
the area, new windows get it as their largest size, and the largest size of
open windows is cut down to it, so fulled windows stop at a taskbar.

Stock XaAES answers 0 (invalid handle) to this call, so programs can tell.
Usage: apply-workarea.py <freemint tree>"""
import sys, os

root = sys.argv[1]
km = os.path.join('xaaes', 'src.km')


def patch(rel, pairs):
    fn = os.path.join(root, km, rel)
    s = open(fn, encoding='latin-1').read()
    for old, new in pairs:
        if new in s:
            continue                    # already applied
        assert s.count(old) == 1, (rel, old[:70], s.count(old))
        s = s.replace(old, new, 1)
    open(fn, 'w', encoding='latin-1', newline='\n').write(s)
    print('patched', rel)


# ---- c_window.c: the area, and keeping it when the menu bar changes ------
area = '''	if (r->g_h > w->g_h)
		r->g_h = w->g_h;
}

/*
 * A desktop work area set by a program, such as a taskbar:
 * wind_set(0, WF_WORKXYWH, x, y, w, h) limits the work area to that
 * rectangle; -1,-1,-1,-1 or the program quitting gives it back.
 */
static GRECT root_base_wa;		/* the area without it */
static bool root_base_set;
static GRECT root_req;
static struct xa_client *root_req_owner;

static void
apply_root_req(void)
{
	GRECT wa;
	struct xa_window *w;

	if (!root_window)
		return;
	if (!root_base_set)
	{
		root_base_wa = root_window->wa;
		root_base_set = true;
	}
	wa = root_base_wa;
	if (root_req_owner)
	{
		short x1 = wa.g_x > root_req.g_x ? wa.g_x : root_req.g_x;
		short y1 = wa.g_y > root_req.g_y ? wa.g_y : root_req.g_y;
		short x2 = wa.g_x + wa.g_w, y2 = wa.g_y + wa.g_h;

		if (root_req.g_x + root_req.g_w < x2)
			x2 = root_req.g_x + root_req.g_w;
		if (root_req.g_y + root_req.g_h < y2)
			y2 = root_req.g_y + root_req.g_h;
		if (x2 - x1 >= 64 && y2 - y1 >= 64)	/* nothing silly */
		{
			wa.g_x = x1;
			wa.g_y = y1;
			wa.g_w = x2 - x1;
			wa.g_h = y2 - y1;
		}
	}
	root_window->wa = wa;
	root_window->rwa = wa;
	for (w = window_list; w; w = w->next)
		if (w != root_window)
			fitin_root(&w->max);
}

void
set_root_workarea(struct xa_client *client, const GRECT *r)
{
	if (r->g_x == -1 && r->g_y == -1 && r->g_w == -1 && r->g_h == -1)
	{
		if (root_req_owner && root_req_owner != client)
			return;
		root_req_owner = NULL;
	}
	else
	{
		root_req = *r;
		root_req_owner = client;
	}
	apply_root_req();
}

void
root_workarea_exit(struct xa_client *client)
{
	if (root_req_owner == client)
	{
		root_req_owner = NULL;
		apply_root_req();
	}
}
'''
patch('c_window.c', [
    ('''	if (r->g_h > w->g_h)
		r->g_h = w->g_h;
}
''', area),
    ('''		root_window->rwa = root_window->wa;
''', '''		root_base_wa = root_window->wa;	/* keep a set work area */
		root_base_set = true;
		apply_root_req();
'''),
])

patch('c_window.h', [
    ('void set_standard_point(struct xa_client *client);\n',
     'void set_standard_point(struct xa_client *client);\n'
     'void set_root_workarea(struct xa_client *client, const GRECT *r);\n'
     'void root_workarea_exit(struct xa_client *client);\n'),
])

# ---- xa_wind.c: wind_set(0, WF_WORKXYWH, ...) ----------------------------
patch('xa_wind.c', [
    ('''		case WF_WHEEL:
		case WF_OPTS:
			break;
		default:
			DIAGS(("WARNING:wind_set for %s: Invalid window handle %d", c_owner(client), wind));''',
     '''		case WF_WHEEL:
		case WF_OPTS:
			break;
		case WF_WORKXYWH:		/* the desktop work area */
			if (wind == 0)
			{
				set_root_workarea(client, (const GRECT *)(pb->intin + 2));
				pb->intout[0] = 1;
				return XAC_DONE;
			}
			/* fall through */
		default:
			DIAGS(("WARNING:wind_set for %s: Invalid window handle %d", c_owner(client), wind));'''),
])

# ---- xa_appl.c: give it back when the program quits ----------------------
patch('xa_appl.c', [
    ('''	client->status |= CS_EXITING;
''', '''	client->status |= CS_EXITING;
	root_workarea_exit(client);
'''),
])
