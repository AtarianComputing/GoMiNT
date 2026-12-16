/*
 * gomac_copy.h - PRIVATE: pixel copies taken from an ACTION GoMac 2.1.1
 * screenshot (reference/macos8/p20.png, 1024x768, Mac OS 8).
 * Never ship this file; builds without GOMAC_COPY fall back to VDI text.
 *
 * '#' = black pixel, '.' = transparent.
 */
#ifndef GOMAC_COPY_H
#define GOMAC_COPY_H

/* "Start" as drawn on the pressed button: 28 x 8, at button x+22, y+6.
 * Unpressed it sits one pixel up and left. */
#define START_W 28
#define START_H 8
static const char *const start_bits[START_H] = {
    ".####.......................",
    "##.....##...............##..",
    "###...####..####..##.#.####.",
    ".###...##......##.####..##..",
    "..###..##...#####.##....##..",
    "...##..##..##..##.##....##..",
    "...##..##..##.###.##....##..",
    "####....##..##.##.##.....##.",
};

/* Clock font, 8 rows.  Glyphs measured from "6:55 PM" in the tray:
 * digits are 6 wide on a 7 pixel advance, ':' is 1 wide with 2 px either
 * side, a space is 4.  Digits other than 6 and 5, and 'A', are drawn in
 * the same style (they are not in the screenshot). */
#define CLK_H 8
typedef struct { char ch; short w; const char *rows[CLK_H]; } CLKGLYPH;

static const CLKGLYPH clk_font[] = {
    { '0', 6, { ".####.", "#....#", "#....#", "#....#", "#....#", "#....#", "#....#", ".####." } },
    { '1', 6, { "..#...", ".##...", "..#...", "..#...", "..#...", "..#...", "..#...", "..#..." } },
    { '2', 6, { ".####.", "#....#", ".....#", "....#.", "...#..", "..#...", ".#....", "######" } },
    { '3', 6, { ".####.", "#....#", ".....#", "..###.", ".....#", ".....#", "#....#", ".####." } },
    { '4', 6, { "....#.", "...##.", "..#.#.", ".#..#.", "#...#.", "######", "....#.", "....#." } },
    { '5', 6, { "#####.", "#.....", "#.....", "#####.", ".....#", ".....#", ".....#", "#####." } },
    { '6', 6, { "..###.", ".#....", "#.....", "#####.", "#....#", "#....#", "#....#", ".####." } },
    { '7', 6, { "######", ".....#", "....#.", "....#.", "...#..", "...#..", "..#...", "..#..." } },
    { '8', 6, { ".####.", "#....#", "#....#", ".####.", "#....#", "#....#", "#....#", ".####." } },
    { '9', 6, { ".####.", "#....#", "#....#", "#....#", ".#####", ".....#", "....#.", ".###.." } },
    { ':', 1, { ".", ".", "#", "#", ".", ".", "#", "#" } },
    { 'A', 5, { "..#..", ".#.#.", "#...#", "#...#", "#####", "#...#", "#...#", "#...#" } },
    { 'P', 5, { "####.", "#...#", "#...#", "#...#", "####.", "#....", "#....", "#...." } },
    { 'M', 9, { "##.....##", "##.....##", "#.#...#.#", "#.#...#.#", "#..#.#..#", "#..#.#..#", "#...#...#", "#...#...#" } },
};
#define CLK_NGLYPHS ((short)(sizeof clk_font / sizeof clk_font[0]))
/* measured: "6" 7..12, ":" 15, "5" 17..22, "5" 24..29, "P" 34..38, "M" 40..48 */
#define CLK_GAP     1   /* empty columns after every glyph */
#define CLK_COLGAP  1   /* one more empty column before ':' */
#define CLK_SPACE   3   /* ' ' adds this on top of the glyph gap */

#endif
