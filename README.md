# 3D Room Scanner

An Arduino scanner that measures a room in 3D with an ultrasonic sensor.
A stepper motor turns the head and a servo tilts the sensor up and down.
Every reading is sent over USB or Bluetooth as a pan angle, a tilt angle and a distance.
Those three numbers become one point of a 3D point cloud.

I designed the body in Onshape and 3D printed it at the Sorbonne Université FabLab.

## How it works

1. The stepper turns the head to a pan angle (every 5 degrees, a full 360 degree turn).
2. At each pan angle the servo moves the sensor through 8 tilt angles, from -10 to +45 degrees.
3. The HC-SR04 sends 3 pings and keeps the median distance.
4. A thermistor measures the air temperature to correct the speed of sound (v = 331.3 + 0.606 T).
5. The Arduino sends `pan,tilt,distance` and the LCD shows the progress.

A full scan is 72 x 8 = 576 points and takes about 5 minutes.
There is also an adaptive mode. It does a coarse pass every 10 degrees, then only fills in the gaps where something changes (edges, objects). It takes about 60 % of the time.

Each reading is turned into a point like this.
θ is the pan angle, φ is the tilt angle, d is the distance, h = 12.9 cm is the height of the tilt axis and L = 1.25 cm is the sensor offset from that axis.

```
x = (L + d) cos φ cos θ
y = (L + d) cos φ sin θ
z = h + (L + d) sin φ
```

## Parts list

| Component | Qty |
|---|---|
| Arduino Uno | 1 |
| HC-SR04 ultrasonic sensor | 1 |
| 28BYJ-48 stepper motor + ULN2003 driver board | 1 |
| SG90 micro servo | 1 |
| 74HC595 shift register | 1 |
| HC-05 Bluetooth module | 1 |
| LCD 1602 (parallel, no I2C) | 1 |
| 10k NTC thermistor | 1 |
| 10k resistor (thermistor divider) | 1 |
| LED | 3 |
| LED resistor | 3 |
| Potentiometer or resistor for LCD contrast | 1 |
| Full size breadboard (830 points) | 1 |
| Jumper wires | about 40 |
| 3D printed parts (see below) | 6 |

## Pin table

Taken from `firmware/scanner_3d/scanner_3d.ino`.

| Arduino pin | Connected to | Note |
|---|---|---|
| D2 | 74HC595 DS (14) | data |
| D3 | 74HC595 SH_CP (11) | clock |
| D4 | 74HC595 ST_CP (12) | latch |
| D5 | LCD D7 | |
| D6 | SG90 signal | tilt |
| D7 | free | planned for a hall sensor (homing) |
| D8 | HC-SR04 ECHO | |
| D9 | HC-SR04 TRIG | |
| D10 | HC-05 TXD | SoftwareSerial RX |
| D11 | HC-05 RXD | SoftwareSerial TX |
| A0 | thermistor divider | 5V, NTC, A0, 10k, GND |
| A1 | LCD RS | |
| A2 | LCD E | |
| A3 | LCD D4 | |
| A4 | LCD D5 | |
| A5 | LCD D6 | |

74HC595 outputs:

| Output | Goes to |
|---|---|
| Q0 to Q3 | ULN2003 IN1 to IN4 (stepper coils) |
| Q4 | READY LED |
| Q5 | SCANNING LED |
| Q6 | BLUETOOTH LED |

The stepper and the LEDs share one shift register. That saves Arduino pins for the LCD.

All modules get 5V and GND from the Arduino. The 74HC595 has MR (10) on 5V and OE (13) on GND.

## 3D printed parts

STL files are in `cad/stl`. They are already turned to the best print orientation, so do not rotate them in the slicer.
The full assembly is in `cad/step` as a STEP file.

| File | Part |
|---|---|
| base.stl | Base with the electronics, LCD window and LED holes |
| top_deck.stl | Lid of the base, holds the stepper |
| turntable.stl | Spinning plate driven by the stepper |
| slide_ring.stl | Low friction ring between the deck and the turntable |
| sensor_frame.stl | Holds the HC-SR04, tilted by the servo |
| helmet.stl | Cover on top of the turntable |

I printed them in PLA on a Prusa MK4S, 0.2 mm layers, 15 % infill, with very few supports.

## How to run it

1. Wire everything like the pin table above.
2. Open `firmware/scanner_3d/scanner_3d.ino` in the Arduino IDE.
3. Select **Arduino Uno** and the right port, then upload.
4. Open the Serial Monitor at **9600 baud**.
5. Send `U` for a full scan, `A` for an adaptive scan, `H` to home, `S` to stop.
6. Switch it on with the sensor facing forward. That position is pan 0.

The data comes out as:

```
START
CFG,72,8
-180,-10,143.5
-180,-2,151.2
...
END
```

By default it also starts a scan on its own every 30 seconds (`AUTO_SCAN` at the top of the code).

## Current status

- [x] CAD design finished (Onshape)
- [x] Wiring finished
- [ ] KiCad schematic
- [x] Firmware written
- [ ] Printing the parts
- [ ] Bluetooth receiver and 3D point cloud viewer
- [ ] First real scan of a room
- [ ] Hand calculations and FEA
- [ ] Video of it scanning

## Limitations

- An ultrasonic sensor has a wide beam (about 15 degrees). Small objects look bigger and corners get rounded.
- Soft surfaces like curtains and sofas absorb the sound, so some points are missing.
- The range is about 2 cm to 4 m.
- The tilt only goes from -10 to +45 degrees. Lower than that the sensor sees its own turntable.
- There is no homing yet. Pan 0 is wherever the head points at power on.
- One scan takes minutes, so it only works for a room that does not move.

## Note on AI

I used Claude (an AI assistant) as a helper on this project. It helped me write and debug parts of the firmware and the Onshape CAD script, and it helped me put this README together. The design choices, the wiring and the printing are mine.

<sub>Yves Galindo-Rodriguez, 2026</sub>
