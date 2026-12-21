# ESPHome ClockOS

ESPHome ClockOS is my work in progress project for an ESPHome based desk clock with an OLED screen and rotary encoder. It is not only a clock and takes inspiration from 2000s era mobile phones.

![Clocks](assets/clocks.jpg)


### Contents
- [Hardware](#hardware)
- [Software](#software)
- [Features](#features)
- [Credits](#credits)
- [Board setup](#board-setup)


## Hardware
I'm building my devices with a "freeform circuits" approach using 1.5mm copper wire for the frames and 1mm wire for the connections to the display, rotary encoder etc, but any other method works too as long as the minimum hardware requirements are met. So far I've had a good time with ESP32 C3 Super Mini boards due to their tiny form factor.

Here are the hardware components used, the required ones are marked with a checkmark.

- [X] ESP32 (I'm using C3 but any ESP32 should work)
- [X] Screen (128x64)
    - Tested SSD1306 and SSD1309
- [X] Rotary encoder
- [ ] Beeper
- [ ] Vibration motor
- [ ] Joystick
- [ ] A / B buttons

## Software
ClockOS is built on the ESPHome platform.

## Features
- Clock, alarm, stopwatch and countdown timer
    - The default clock face shows a bell icon and the alarm time when the alarm is on
- Games (Breakout and Snake)
- Demos (examples of what can be done with graphics)
- Floorplan (for controlling entities in the house: press to toggle, or press then turn to dim or change the color of lights marked for it)
- Calculator
- Settings
- Display timeout
- System screens: status (network and debug info), log viewer and an About page with a QR code
- OTA progress screen while a firmware update is uploading

### Menu system
The default screen is the Clock, and clicking the encoder opens the main menu.

- **Turn** the encoder to move through the menu or change a value
- **Press** to select an item
- **Hold** the knob for 1 second to go back: in the menu it finishes editing a value or goes up one level (leaving the menu from the top level), and anywhere else it exits to the clock. A short rumble confirms the hold.

Every menu also starts with a `⏴ Back` item, left out of the tree below. The menu hierarchy outlines the current features of the project:

    [ Main Menu ]
    ├── Clock ⏵
    │   ├── Default clock
    │   ├── Analog clock
    │   ├── Alarm ⏵
    │   │   ├── Alarm [OFF]
    │   │   ├── Hour [9.0]
    │   │   └── Minute [30.0]
    │   ├── Stopwatch
    │   └── Timer
    ├── Games ⏵
    │   ├── Autoplay [OFF]
    │   ├── Demos ⏵
    │   │   ├── DVD (bouncing DVD logo screensaver)
    │   │   ├── Spin (spinning ball animation)
    │   │   ├── Cat & Yarn
    │   │   ├── Pinball (WIP) ⏵
    │   │   ├── Tokyo Bunny
    │   │   ├── Bunny Wiggle
    │   │   ├── Doodles
    │   │   ├── Text Input (WIP)
    │   │   ├── Pixel paint
    │   │   └── Showcase
    │   ├── Breakout ⏵
    │   │   └── Play
    │   └── Snake ⏵
    │       ├── Play
    │       ├── Speed [7.0]
    │       └── Walls [ON]
    ├── Sounds ⏵
    │   ├── Mario
    │   ├── Star Wars
    │   ├── Mission Impossible
    │   ├── Barbie Girl
    │   └── ...
    ├── Tools ⏵
    │   ├── Turn off all lights
    │   ├── Floorplan
    │   ├── Calc
    │   ├── Joystick test (needs joystick)
    │   └── Colmi Ring (opt-in: battery, live heart rate, SpO2, today's steps and heart-rate log, sleep and skin temperature from a Colmi smart ring)
    ├── Settings ⏵
    │   ├── Brightness [50.0]
    │   ├── Screen timeout [2.0]
    │   ├── Rumble [ON]
    │   ├── Sound [ON]
    │   ├── Volume [40.0]
    │   ├── Wifi [ON]
    │   └── Joystick ⏵ (needs joystick)
    │       ├── Calibrate
    │       └── Reset calibration
    └── System ⏵
        ├── Status
        ├── Logs
        ├── About
        ├── Restart
        └── Factory Reset


### Games

#### Breakout
![Breakout Game Screenshot](assets/breakout-screen-1.png)

This is my take on Breakout / Arkanoid. It's played by moving the paddle with the rotary encoder. Features:

- Level progression: more bricks, power-ups and speed on each level
- Power-ups:
    - Extra life
    - Widen paddle
    - Wonky bricks: moves bricks around randomly
    - Multiball: spawn a new ball at the top of the screen above the paddle (max 10 balls simultaneously)
    - Shield which saves one ball from missing the paddle, can be stacked
    - Shooter: gives the paddle a shooter which shoots projectiles at the bricks damaging them, can be stacked once for a dual shooter
    - Question mark: shuffle all powerups randomly
- Autoplay: the game can play itself


[Code](clockos/packages/games/breakout/breakout.cpp)

#### Snake
Simple Snake clone, features:
- Control snake direction by turning the head left & right with the rotary encoder
- 4 pickups available at all times
- Ability to change game speed
- Ability to enable/disable walls
    - When disabled the snake warps to the other side when crossing the screen edge

[Code](clockos/packages/games/snake/snake.cpp)

# Credits
- First of all, shoutout to ESPHome for making this possible!
- [Peter Akimoto](https://x.com/pakimotochi)
    - Artistic supervision & motivation ❤️
    - Tokyo Bunny
    - Bunny Wiggle animation

# Board setup
A board config such as [main.yaml](main.yaml) sets `substitutions` for your hardware (chip variant, display, GPIO pins, Wi-Fi credentials) and includes the standard package set:

```yaml
packages:
  - !include clockos/packages/defaults.yaml
```

[defaults.yaml](clockos/packages/defaults.yaml) lists every package a standard build loads. Optional input hardware (up/down buttons, A/B buttons, joystick) is commented out there. Uncomment the lines that match your wiring.

If you fit a joystick, calibrate it on the device with *Settings > Joystick > Calibrate*: let go of the stick, push it right, push it up, then circle it to the edges and press to save. If the first step keeps saying the stick moved, the supply is probably noisy (some battery chargers are): calibrate on a stable power supply. The result is stored in flash and survives restarts and firmware updates. *Reset calibration* (also a button in Home Assistant, along with *Calibrate joystick*) goes back to the defaults. Those defaults are the `clockos_joystick_*` substitutions (min, center and max voltage per axis, axis inversion, dead zone); override them in your device config to ship a device that is calibrated from the start. The instructions are at the top of [joystick.yaml](clockos/packages/joystick.yaml), and the *Tools > Joystick test* page shows the voltages and which calibration is in use. Tilting the stick up or down also scrolls menus like a knob, with a key-repeat while held; the `clockos_joystick_step_*` and `clockos_joystick_repeat_*` substitutions tune how that feels.
