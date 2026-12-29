import csv, json, os, threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from datetime import datetime, timedelta
import paho.mqtt.client as mqtt

from config import BASE, BROKER
FILE = "readings.csv"
seen = set()

if os.path.exists(FILE):
    with open(FILE) as f:
        seen = {(int(r["boot"]), int(r["seq"])) for r in csv.DictReader(f)}
else:
    with open(FILE, "w", newline="") as f:
        csv.writer(f).writerow(["measured_at", "received_at", "boot", "seq", "temp", "hum", "rise"])

def on_connect(client, userdata, flags, reason, props):
    client.subscribe(BASE + "/data")
    print("Listening...")

def on_message(client, userdata, msg):
    try:
        d = json.loads(msg.payload)
        key = (int(d["boot"]), int(d["seq"]))
        now = datetime.now()
        if key not in seen:
            measured = now - timedelta(seconds=d["age"])
            with open(FILE, "a", newline="") as f:
                csv.writer(f).writerow([measured.isoformat(timespec="seconds"),
                    now.isoformat(timespec="seconds"), *key, d["temp"], d["hum"], d["rise"]])
            seen.add(key)
            print(f"seq {key[1]} age {d['age']}s temp {d['temp']} rise {d['rise']}%")
        client.publish(BASE + "/ack", f"{key[0]}:{key[1]}")
    except (ValueError, KeyError, TypeError) as e:
        print("Ignored bad message:", e)

client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
client.on_connect = on_connect
client.on_message = on_message
class Web(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path == "/data":
            with open(FILE) as f:
                rows = sorted(csv.DictReader(f), key=lambda r: r["measured_at"])
            body, kind = json.dumps(rows[-200:]).encode(), "application/json"
        elif self.path == "/":
            with open("dashboard.html", "rb") as f:
                body, kind = f.read(), "text/html; charset=utf-8"
        else:
            return self.send_error(404)
        self.send_response(200)
        self.send_header("Content-Type", kind)
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *args):
        pass

server = ThreadingHTTPServer(("127.0.0.1", 8000), Web)
threading.Thread(target=server.serve_forever, daemon=True).start()
print("Dashboard: http://localhost:8000")
client.connect(BROKER, 1883)
client.loop_forever()
