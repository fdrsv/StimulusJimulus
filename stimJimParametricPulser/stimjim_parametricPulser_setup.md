# StimJim ParametricPulser Setup (Windows 11)

This is the exact workflow i used: **Arduino IDE + Teensy support**, then **Python venv + MarinM StimJimGUI**, launched via a **.bat + Desktop shortcut**.  
Official reference: https://bitbucket.org/natecermak/stimjim/src/master/

---

## 1) Flash the StimJim firmware to the Teensy via Arduino IDE

1. Install **Arduino IDE 2.x** https://www.arduino.cc/en/software/
2. Install **Teensy board support** (PJRC) so **Teensy 3.5** appears as a board, ref: https://www.pjrc.com/teensy/td_download.html
3. In Arduino IDE:
   - click File > Preferences (on MacOS, click Arduino IDE > Settings). On Windows 11 laptops a with small touchscreen display, you may need to scroll down to even if no scrollbar appears. In "Additional boards manager URLs", paste this link: https://www.pjrc.com/teensy/package_teensy_index.json
   - **Tools → Board**: select **Teensy 3.5**
   - **Tools → USB Type**: **Serial**
4. Downlaod the repo from https://bitbucket.org/natecermak/stimjim/downloads/
5. Copy the /lib/stimjim folder to the appropriate arduino "libraries" folder on your computer. This is typically My Documents/Arduino/libraries and on linux it is typically ~/Arduino/libraries.
6. In Arduino IDE navigate to the StimJim firmware `stimjimPulser.ino` from folder stimjimPulser and load it.
7. Click Verify. At this point you should be prompted by a Teensy popup window to press the **PROGRAM** button on StimJim box once, do so.
8. Click Upload. You should be able to detect the Stimjim should self-report (via the serial connection, visible using the "Serial Monitor" tool in the Arduino IDE) on a handful of calibration routines it runs. Example output looks as follows:
```
Booting StimJim ParametricPulser on Teensy 3.5
Initializing inputs...
ADC offsets (+-2.5V): ...
ADC offsets (+-10V): ...
current offsets: ...
voltage offsets: ...
type HELP for a list of commands
Ready to go!
```

---

## 2) Install CoolTerm
CoolTerm is used to communicate with the StimJim CLI.

Download: https://freeware.the-meiers.org/
- Install and launch CoolTerm.
- Load provided `.CoolTermSettings`

## 3) Key Settings
Our repository contains a file:

stimjim_cli.CoolTermSettings

Load it: Connection → Load Connection Settings
Select: stimjim_cli.CoolTermSettings

Key Settings:
- Baud: 9600
- Line Mode ON
- Local Echo ON
- Enter sends LF

## 4) Basic Commands - see PDF for more details

### Define square pulse
DEF WAVE slot=1 type=SQUARE ch=0 mode=V amp=2000mV width=200us

### Define gaussian
DEF WAVE slot=2 type=GAUSS ch=0 mode=V dur=200ms dt=5ms amp=7000mV sigma=40ms

### Define train
DEF TRAIN slot=3 base=1 period=16667us dur=2s

### Run
ARM 3
RUN

### Stop
STOP

### List
LIST

## 5) Notes
- DOUT outputs 3.3V marker (200ms default)
- Verify signals on oscilloscope before experiments
