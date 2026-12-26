#pragma once

// The iron and cloth the menus are made of (hud*.cpp), over overlay.h: a panel of dark woven stuff in a riveted iron frame,
// the sunken blocks and black wells on it, burnt-orange titles, lists with a pale bar on the row chosen, crossed boxes, blue
// wedge sliders, bevelled buttons, and the red field of the dead behind the title. All of it is drawn or painted here, in
// code: there are no picture files.

#include <string>

#include "overlay.h"

namespace illyria::native::ui {

// Inks. (kDark: on the pale bar.)
constexpr Colour kInk = rgba(0xEFE8D6), kDim = rgba(0xB3A994), kOff = rgba(0x7C7466), kOrange = rgba(0xDB8A35), kGold = rgba(0xE8C25A), kRed = rgba(0xFF6A50), kDark = rgba(0x17130D),
                 kDarkDim = rgba(0x4A4234), kPale = rgba(0xBDB79F);

void backdrop(Overlay& o, float w, float h);           // the title's: opaque, over everything
void dim(Overlay& o, float w, float h);                // a fight held behind a menu
void panel(Overlay& o, float x, float y, float w, float h);
void section(Overlay& o, float x, float y, float w, float h);  // a sunken block of the panel
void well(Overlay& o, float x, float y, float w, float h);     // the black of a list
void chosen(Overlay& o, float x, float y, float w, float h);   // the pale bar
void hover(Overlay& o, float x, float y, float w, float h);    // the row under the pointer
void focus(Overlay& o, float x, float y, float w, float h);    // what the keys are on, where there is no bar
void scrollbar(Overlay& o, float x, float y, float h, float at, float shown);  // 0..1: where, and how much of it is seen
constexpr float kBar = 16;                             // a scrollbar's width
void check(Overlay& o, float x, float y, bool on, bool off = false);  // 15 points a side; `off`: cannot be changed
constexpr float kCheck = 15;
void slider(Overlay& o, float x, float y, float w, float value);  // 14 tall
constexpr float kSlider = 14;
void button(Overlay& o, float x, float y, float w, float h, const std::string& label, bool lit, bool off = false, float size = 15);
void mapFrame(Overlay& o, float x, float y, float w, float h);  // round the map in the corner (x, y, w, h: the map itself)
void plate(Overlay& o, float x, float y, float w, float h);  // a dark plate over the field, for the HUD's own lines

}  // namespace illyria::native::ui
