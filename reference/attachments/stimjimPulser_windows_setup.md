# default stimjimPulser + GUI on Windows 11 setup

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
Booting StimJim on Teensy 3.5!
Initializing inputs...
ADC offsets (+-2.5V): -11.030000, -11.150000
ADC offsets (+-10V): -10.220000, -10.340000
current offsets: 11, 8
voltage offsets: 0, 0
Ready to go!
```

---

## 2) Install MarinM StimJimGUI (Python venv)
Download the repo at https://codeberg.org/MarinM/StimJimGUI.git and open **PowerShell** in that root folder.

### Create a venv
```powershell
python -m venv StimJimGUI
```

### Allow venv activation (one-time)
```powershell
Set-ExecutionPolicy -Scope CurrentUser RemoteSigned
```

### Activate the venv
```powershell
.\StimJimGUI\Scripts\Activate.ps1
```

### Install dependencies
```powershell
python -m pip install --upgrade pip
pip install pyserial numpy pyqt5
```

### Run the GUI (autodetect serial port)
```powershell
python .\StimJimGUI.py -v
```
---

## 3) Make a double-click launcher (.bat) + Desktop shortcut

Create `run_stimjim_gui.txt` next to `StimJimGUI.py` with this line:

```notepad
"%~dp0StimJimGUI\Scripts\python.exe" "%~dp0StimJimGUI.py" -v
```
save, close and rename the .txt to .bat

- Double-click `run_stimjim_gui.bat` to start the GUI.
- Create a **Desktop shortcut** pointing to `run_stimjim_gui.bat`.

---

## 4) Notes / quick troubleshooting

- If the GUI says it can’t open the device:
  - Close Arduino **Serial Monitor** (only one program can own the port).
  - Unplug/replug the StimJim.
  - Ensure firmware was built with **USB Type = Serial**.
- If imports fail (e.g., `No module named 'serial'`), you are not using the venv:
  - Run `.\StimJimGUI\Scripts\Activate.ps1` then re-run, **or**
  - Use the venv Python directly in the terminal:
    ```powershell
    .\StimJimGUI\Scripts\python.exe .\StimJimGUI.py -v
    ```
