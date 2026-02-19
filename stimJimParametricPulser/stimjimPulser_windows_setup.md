# StimJim (Teensy) + MarinM StimJimGUI on Windows 11 (quick setup)

This is the exact workflow i used: **Arduino IDE + Teensy support**, then **Python venv + StimJimGUI**, launched via a **.bat + Desktop shortcut**.  
Port **autodetect works** (COM number may vary), so we do **not** hardcode `COM#`.

---

## 1) Flash the StimJim firmware to the Teensy (Arduino IDE)

1. Install **Arduino IDE 2.x**.
2. Install **Teensy board support** (PJRC) so **Teensy 3.5** appears as a board.
3. In Arduino IDE:
   - **Tools → Board**: select **Teensy 3.5**
   - **Tools → USB Type**: **Serial** (recommended)
4. Open the StimJim firmware `.ino` and click **Upload**.  
   If upload stalls, press the Teensy **PROGRAM** button once.

---

## 2) Install MarinM StimJimGUI (Python venv)

Open **PowerShell** in the folder containing `StimJimGUI.py` (repo root or that folder).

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
python .\StimJimGUI.py
```

(Optional verbosity)
```powershell
python .\StimJimGUI.py -v
```

---

## 3) Make a double-click launcher (.bat) + Desktop shortcut

Create `run_gui.bat` next to `StimJimGUI.py` with this line:

```bat
"%~dp0StimJimGUI\Scripts\python.exe" "%~dp0StimJimGUI.py" -v
```

- Double-click `run_gui.bat` to start the GUI.
- Create a **Desktop shortcut** pointing to `run_gui.bat`.

---

## 4) Notes / quick troubleshooting

- If the GUI says it can’t open the device:
  - Close Arduino **Serial Monitor** (only one program can own the port).
  - Unplug/replug the Teensy.
  - Ensure firmware was built with **USB Type = Serial**.
- If imports fail (e.g., `No module named 'serial'`), you are not using the venv:
  - Run `.\StimJimGUI\Scripts\Activate.ps1` then re-run, **or**
  - Use the venv Python directly:
    ```powershell
    .\StimJimGUI\Scripts\python.exe .\StimJimGUI.py -v
    ```
