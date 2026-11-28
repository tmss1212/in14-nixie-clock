# IN-14 Nixie Tube Clock

![Finished IN-14 Nixie tube clock](media/public-photos/finished-clock.jpg)

A six-digit Nixie clock built around an ESP32, with GPS-assisted timekeeping, an OLED status display, RGBW lighting, and a custom enclosure.

[Project homepage](https://seita-mission.duckdns.org:8443/electronics-lab/nixie-clock/)

## Features

- Hours, minutes, and seconds on six IN-14 tubes.
- DS3231 RTC timekeeping with manual GPS time synchronization and RTC fallback.
- Five selectable city time zones: New York, Moscow, Berlin, Beijing, and Tokyo, with daylight-saving handling for New York and Berlin.
- Hourly anti-poisoning and a five-second digit cycle before manual GPS synchronization.
- RGBW lighting modes and four brightness levels, controlled by two buttons.
- OLED status display and startup, time-zone, and synchronization animations.

## Hardware

The clock uses an ESP32 development board, two HV5122 display drivers, a DS3231 RTC, a GPS receiver, an SH1106 OLED, and six SK6812 RGBW LEDs. The assembly uses three boards, two control buttons, and a 12 V power input. The [bill of materials](BOM/IN14_Nixie_Clock_Used_BOM.xlsx) lists the parts used.

## System Architecture

The 12 V input feeds the high-voltage supply for the Nixie anodes and a 5 V converter for the control electronics. The ESP32 drives the two HV5122s through a 74AHCT125 buffer, reads the RTC and OLED over I2C, receives GPS data over serial, and controls the lighting and buttons. The [KiCad schematic](hardware/circuit/Nixie.kicad_sch) and [PDF schematic](hardware/circuit/Nixie-public.pdf) document the circuit.

## Mechanical Design

The clear acrylic cover uses finger joints and openings for the display, controls, and GPS. The custom CAD-designed bottom plate is 3D printed and screwed to the clock's four feet. The repository includes acrylic cutting layouts, enclosure drawings, bottom-plate CAD, and printable files.

## Firmware

The [PlatformIO project](firmware/esp32_rtc_test/) targets an ESP32 development board using the Arduino framework. It integrates timekeeping and GPS synchronization with tube driving, lighting, button input, OLED status, and animations. Its library dependencies are listed in [platformio.ini](firmware/esp32_rtc_test/platformio.ini).

## Repository Structure

```text
BOM/                  Used-parts bill of materials
docs/                 Enclosure design presentation
firmware/             ESP32 PlatformIO source
hardware/bottom/      Bottom-plate CAD and print files
hardware/circuit/     KiCad project and schematic PDF
hardware/cover/       Acrylic cutting layouts
media/public-photos/  Metadata-stripped project photographs
```

## Files and Artifacts

- [Bill of materials](BOM/IN14_Nixie_Clock_Used_BOM.xlsx)
- [Circuit schematic (PDF)](hardware/circuit/Nixie-public.pdf) and [KiCad source](hardware/circuit/Nixie.kicad_sch)
- [Acrylic layouts](hardware/cover/) and [enclosure presentation](docs/cover-design-public.pptx)
- [Bottom-plate CAD, STL, 3MF, and GCODE](hardware/bottom/)
- [Firmware source and PlatformIO configuration](firmware/esp32_rtc_test/)
- [Project photos](media/public-photos/)

Demo videos are available on the project homepage and are not included in this repository.

## Project Status

The clock has been assembled and operates with the features described above. This repository collects its current design files and firmware.

## Safety

The Nixie supply operates at approximately **170 V**. High voltage can cause serious injury, and capacitors can retain charge after power is removed. Disconnect power and verify that the circuit is discharged before handling it; work only with appropriate high-voltage knowledge and precautions.