# BatterWatch Capstone

Wokwi simulation: https://wokwi.com/projects/484727728375146497
A complete IoT system that watches dosa/idli batter ferment: ESP32 device, MQTT transport and a web dashboard.

## System diagram
```mermaid
flowchart LR
  S["DHT22 and HC-SR04"] --> E["ESP32 device"]
  E --> A["LED and buzzer"]
  E -->|data| B["MQTT broker"]
  B -->|data| R["receiver.py"]
  R -->|ack| B
  B -->|ack| E
  R --> C["readings.csv"]
  C --> D["Web dashboard"]
```

## Run it
1. In Wokwi, copy your earlier project. Replace `sketch.ino` and add a file `secrets.h` (copy of `secrets.example.h` with your own topic). Keep `diagram.json` and `libraries.txt`.
2. On the computer, copy `config.example.py` to `config.py` and set the same topic.
3. Run `python -m pip install "paho-mqtt>=2.0"`, then `python receiver.py`.
4. Open http://localhost:8000 and start the simulation.
5. Test: outage button (press, wait 40 s, press again), then distance 12 cm to 7 cm.

## Power
- CPU runs at 80 MHz and Wi-Fi modem sleep is on.
- Use a 60 s sample interval for a real batch (`SAMPLE_MS`); run from a USB adapter.
- Deep sleep is not used: it would clear the RAM queue. Current draw has not been measured.

## Reliability
- Offline queue of 720 readings, deleted only after acknowledgement.
- Non-blocking reconnect with backoff; duplicates ignored by the receiver.
- Watchdog reboots a hung loop. The local alert works without a network.
- The dashboard warns when data stops arriving.

## Secrets
Wi-Fi details and the topic live in `secrets.h` and `config.py`, both listed in `.gitignore`. They are still compiled into the device's flash, and a public Wokwi project shows `secrets.h`, so never put a real password there.

## Limitations
- A reset loses the queue and the starting batter height.
- The public broker has no login or encryption.
- The dashboard runs only on the computer running `receiver.py`.
