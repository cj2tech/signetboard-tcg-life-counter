#pragma once
// The added power button and sleep. (The simulator has its own version of these.)
//
// The button goes between pin 3 (IO46) and pin 2 (GND) of the "expansion IO"
// socket. NOT pin 4 (IO45): high at power-on, that one sets the flash chip's
// voltage. The chip's own pull-up is used, so no resistor is needed, and a
// board without the button works as before.
//
// IO46 can wake the chip from light sleep only. That keeps the memory, so the
// game goes on where it was, without a restart. All functions run in the LVGL task.

void power_button_init();
bool power_button_down();     // a press too short to be seen is still reported, twice in a row

void power_touch(bool on);    // the touch controller

// Everything off until the button is pressed: panel, sound chip and processor.
// The light, touch and the radio have to be off already. When it returns the
// panel runs again, with the light still off. False: it did not sleep.
bool power_sleep();
