# ESP32 Smart Temperature Monitor

Build a small device that checks the temperature and humidity every 2.5 seconds. The red LED turns on at **30°C or above**. If Wi-Fi drops, the device keeps checking the temperature and saves readings in memory. When Wi-Fi returns, it delivers the saved readings in order.

> **Start with the recorded demo.** Open the [dashboard](dashboard/index.html) in your browser and click **Show recorded demo** to see the 32°C alert and three recovered readings from the Wokwi test.

To run the circuit yourself, start with Step 1. You only need a browser and a text editor.

![Dashboard showing the temperature alert, outage recovery results, and recovered readings](docs/dashboard-demo.png)

## How it works

1. The **DHT22 sensor** measures temperature and humidity. The **ESP32** reads those numbers every 2.5 seconds.
2. The ESP32 compares the temperature with **30°C** and controls the red LED. That decision happens on the board and works during an outage.
3. The ESP32 numbers each reading and adds it to a **queue**, a waiting list in memory. When the connection is available, it sends the oldest reading first. During an outage, the readings wait in the queue.
4. The **dashboard** shows the delivered readings. In Wokwi, it loads them from the serial log. On a physical ESP32, it receives them over Wi-Fi through the local Python server.

## Project files

```text
p2/
├── README.md
├── esp32_temperature_monitor/
│   ├── esp32_temperature_monitor.ino   ESP32 program
│   ├── diagram.json                    Wokwi parts and wiring
│   └── libraries.txt                  Wokwi sensor library name
├── dashboard/
│   ├── index.html                     Browser dashboard and Wokwi log import
│   └── server.py                      Optional live receiver for a physical ESP32
└── docs/
    └── dashboard-demo.png             Screenshot from the recorded demo
```

## Step 1. Set up Wokwi

1. Open the [ESP32 and DHT22 starter in Wokwi](https://wokwi.com/projects/322410731508073042). It already has the three tabs and the sensor library you need.
2. In its `.ino` tab, select all the text and paste the contents of [esp32_temperature_monitor.ino](esp32_temperature_monitor/esp32_temperature_monitor.ino).
3. In its `diagram.json` tab, select all the text and paste the contents of our [diagram.json](esp32_temperature_monitor/diagram.json).
4. Check that the `libraries.txt` tab contains `DHT sensor library for ESPx`. If the tab is missing, open **Library Manager**, press **+**, and add that library. [Wokwi library guide](https://docs.wokwi.com/guides/libraries)
5. Press the green **Start Simulation** button. Leave the sketch settings at their defaults. The switch controls simulated Wi-Fi. Look for the green LED and a `READ` line below the circuit.

## Step 2. Make the temperature alert work

1. Click the DHT22 sensor. It lets you change temperature and humidity while the simulation runs. [Wokwi DHT22 guide](https://docs.wokwi.com/parts/wokwi-dht22)
2. Try **29°C**. Wait for the next `READ` line. The red LED should be off and the line should say `NORMAL`.
3. Try **30°C**. The red LED should turn on. The next `READ` line should say `HIGH TEMPERATURE`.
4. Try **31°C**, then go back to **29°C**. The LED should stay on at 31°C and turn off again at 29°C.

## Step 3. Show what happens when Wi-Fi drops

1. Click the slide switch so its handle moves right. The green LED should go off. Wait for two or three readings and note their numbers. `Pending` should increase while delivery is paused.
2. While the switch is still on the right, raise the sensor to **32°C**. The red LED should come on even though the green LED is off.
3. Click the switch again so its handle moves left. This simulates a reconnection. Look for `Wi-Fi connected` and `SERIAL DELIVERY` lines for the same readings you noted. Check that they arrive oldest first. When the queue empties, the ESP32 prints a `RECOVERY` line with the number delivered, the number dropped, and the time from connection loss to an empty queue.
4. For a longer outage test, leave the switch on the right for at least **65 seconds**. The buffer holds 24 readings in RAM. When it fills, the oldest reading drops and a `QUEUE FULL` message records its number. Restarting the ESP32 clears any pending readings.

## Step 4. See the delivered readings in the dashboard

1. Open [dashboard/index.html](dashboard/index.html) in a browser. You can double-click the file in File Explorer. No server is needed for this step.
2. Copy the Wokwi serial monitor output after reconnecting. You can copy the entire log or just the lines starting with `SERIAL DELIVERY` and `RECOVERY`.
3. Paste it into **Load a Wokwi log** and click **Load readings**. Read **Last outage recovery** and compare the dashboard's reading numbers with your notes from Step 3. The total time includes the outage itself and the time needed to send the readings afterward.

The simulation uses the switch to represent the connection and the serial monitor to represent delivery. It exercises the alert and queue without depending on an outside network. The dashboard labels this as an imported snapshot. For live uploads over Wi-Fi and HTTP, use the physical ESP32 setup below.

If Wokwi reports `DHTesp.h` missing, check the library name in Step 1. If the serial monitor shows `Pending` increasing but no `SERIAL DELIVERY`, slide the switch left and wait for `Wi-Fi connected`. If the dashboard says no valid readings were found, copy the full `SERIAL DELIVERY` lines, including the text between `{` and `}`.

## Step 5. Understand the code in this order

| Read this part | What it does | Try changing |
| --- | --- | --- |
| Constants at the top | Set the pins, threshold, and timing | Change `ALERT_CELSIUS` from `30.0` to `28.0` and test it. |
| `takeReading()` | Read the sensor, control the red LED, and add a reading to the queue | Trace where the reading number increases. |
| `updateWifi()` | Read the switch and control the green LED | Find which line turns Wi-Fi off. |
| `deliverReading()` | Print a serial delivery or send a reading to the HTTP receiver | Match a `READ` number with its `sequence` in the delivery log. |
| `loop()` | Give each task time to run and remove a reading after delivery succeeds | Explain why the alert still works when Wi-Fi is off. |

## Optional. Wire a real ESP32 and send live readings

**Parts** · An ESP32 DevKit, a DHT22, one red LED, one green LED, two 220 Ω resistors, one 10 kΩ resistor, an SPDT slide switch, a breadboard, jumper wires, and a data USB cable. Check your board's GPIO labels. GPIO numbers refer to the labels on the board.

| Part | Wiring |
| --- | --- |
| DHT22 | VCC to 3.3 V, DATA to GPIO 15, GND to ground. Add the 10 kΩ resistor between DATA and 3.3 V for a bare sensor. DHT22 modules may already have a pull-up. |
| Red LED | GPIO 26 → 220 Ω resistor → LED anode. LED cathode → ground. |
| Green LED | GPIO 27 → 220 Ω resistor → LED anode. LED cathode → ground. |
| Slide switch | Center terminal to GPIO 32, one outer terminal to ground, and the other outer terminal left open. The program enables GPIO 32's internal pull-up. |

1. Install **Arduino IDE**. From Boards Manager, install **esp32 by Espressif Systems**, then select **ESP32 Dev Module** for a generic ESP32 DevKit and choose its serial port. Install **DHT sensor library for ESPx** from Library Manager. [Espressif Arduino setup](https://docs.espressif.com/projects/arduino-esp32/en/latest/installing.html)
2. Install Python 3 if needed. From PowerShell in the project folder, run the live receiver. It uses Python's standard library and creates a local SQLite database.

   ```powershell
   python dashboard/server.py --host 0.0.0.0
   ```

   If you use `uv`, the equivalent is `uv run --python 3.12 dashboard/server.py --host 0.0.0.0`. Open `http://127.0.0.1:8000` in your browser. Keep the server running and use your own trusted local network.

3. Run `ipconfig` and find your computer's Wi-Fi **IPv4 Address**. Put your Wi-Fi name and password into `WIFI_SSID` and `WIFI_PASSWORD` in a local copy of the sketch. Change `RECEIVER_URL` to `http://YOUR_COMPUTER_IP:8000/api/readings` using that IPv4 address. Keep passwords out of the copy you share.
4. Upload the sketch. Open Arduino IDE's Serial Monitor at **115200 baud**. Once connected, check for `HTTP DELIVERY` in the log and new readings in the dashboard. The dashboard refreshes every three seconds. If Windows Firewall prompts about Python, allow it only on your private network if you want the ESP32 to reach it.
5. Flip the switch to interrupt Wi-Fi and repeat Step 3. To test a receiver outage, stop Python with **Ctrl+C** while Wi-Fi stays on. The firmware keeps pending readings if a request fails. Restart Python and watch delivery resume. The receiver stores a retried reading once even when the same request arrives twice.
6. After a Wi-Fi outage, you can paste the physical ESP32's `RECOVERY` line into the dashboard to see the totals. Click **Resume live readings** to return to the HTTP receiver.

## Show it in a VVDN interview

Record a short demo that shows **29°C → 32°C → switch Wi-Fi off → readings queue → switch Wi-Fi on → queued readings arrive**. Show the red and green LEDs, the reading numbers in the log, and the dashboard's recovery totals. State whether you ran the simulator or a real device.

In the recorded Wokwi run, readings **#5, #6, and #7** arrived in order. The dashboard shows **3 delivered**, **0 dropped**, and **8.2 seconds** from connection loss to an empty queue. The total depends on how long you leave the switch off.

In a separate Wokwi test, the longer outage filled the 24-reading buffer and dropped the two oldest readings, **#8 and #9**. The ESP32 delivered the rest in order, along with new readings taken while the queue drained. The report showed **27 delivered**, **2 dropped**, and **73.6 seconds** total.

Practice this explanation in your own words. “I built a small temperature monitor with an ESP32. It keeps warning locally if the network drops. I used a numbered queue to check that readings came back in order and tested the alert at the exact threshold.”

## Share it as a GitHub project

1. Create an empty repository named `esp32-smart-temperature-monitor`. Choose **Public** if you want someone at VVDN to open the link without requesting access. [Create a GitHub repository](https://docs.github.com/en/repositories/creating-and-managing-repositories/creating-a-new-repository)
2. Upload `README.md`, `.gitignore`, `esp32_temperature_monitor/`, `dashboard/`, and `docs/`. Keep the folder structure and use the original Wi-Fi settings from this project. [Upload project files](https://docs.github.com/en/repositories/working-with-files/managing-files/adding-a-file-to-a-repository)
3. Add the repository link to your résumé. In your interview, open the dashboard with **Show recorded demo** first, then use Wokwi to show the switch and red LED in action.
