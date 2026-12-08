"""Receive ESP32 readings on a local network and serve the browser dashboard."""

import argparse
import json
import re
import sqlite3
from contextlib import closing
from datetime import datetime, timezone
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit


DASHBOARD = Path(__file__).with_name("index.html")
DEFAULT_DATABASE = Path(__file__).with_name("readings.sqlite3")
MAX_BODY_BYTES = 1024


def init_database(path):
    with closing(sqlite3.connect(path)) as db, db:
        db.execute("""
            CREATE TABLE IF NOT EXISTS readings (
                id INTEGER PRIMARY KEY,
                device TEXT NOT NULL,
                boot TEXT NOT NULL,
                sequence INTEGER NOT NULL,
                uptime_ms INTEGER NOT NULL,
                temperature_c REAL NOT NULL,
                humidity_pct REAL NOT NULL,
                alert INTEGER NOT NULL,
                received_at TEXT NOT NULL,
                UNIQUE (device, boot, sequence)
            )
        """)


def validate_reading(data):
    if not isinstance(data, dict):
        raise ValueError("Expected a JSON object.")

    device = data.get("device")
    boot = data.get("boot")
    if not isinstance(device, str) or not re.fullmatch(r"[a-f0-9]{12}", device):
        raise ValueError("Invalid device ID.")
    if not isinstance(boot, str) or not re.fullmatch(r"[a-f0-9]{16}", boot):
        raise ValueError("Invalid boot ID.")

    sequence = data.get("sequence")
    uptime_ms = data.get("uptime_ms")
    if type(sequence) is not int or not 1 <= sequence <= 0xFFFFFFFF:
        raise ValueError("Invalid sequence number.")
    if type(uptime_ms) is not int or not 0 <= uptime_ms <= 0xFFFFFFFF:
        raise ValueError("Invalid device uptime.")

    temperature = data.get("temperature_c")
    humidity = data.get("humidity_pct")
    alert = data.get("alert")
    if type(temperature) not in (int, float) or not -40 <= temperature <= 80:
        raise ValueError("Temperature must be between -40 and 80 °C.")
    if type(humidity) not in (int, float) or not 0 <= humidity <= 100:
        raise ValueError("Humidity must be between 0 and 100%.")
    if type(alert) is not bool:
        raise ValueError("The alert field must be true or false.")

    return device, boot, sequence, uptime_ms, temperature, humidity, alert


class DashboardServer(ThreadingHTTPServer):
    def __init__(self, address, database):
        self.database = database
        super().__init__(address, DashboardHandler)


class DashboardHandler(BaseHTTPRequestHandler):
    def setup(self):
        self.request.settimeout(5)
        super().setup()

    def reply(self, status, content_type, body):
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def reply_json(self, status, data):
        self.reply(status, "application/json", json.dumps(data).encode("utf-8"))

    def do_GET(self):
        path = urlsplit(self.path).path
        if path == "/":
            self.reply(HTTPStatus.OK, "text/html; charset=utf-8", DASHBOARD.read_bytes())
        elif path == "/api/readings":
            with closing(sqlite3.connect(self.server.database)) as db:
                db.row_factory = sqlite3.Row
                rows = db.execute("""
                    SELECT device, boot, sequence, uptime_ms, temperature_c,
                           humidity_pct, alert, received_at
                    FROM readings ORDER BY id DESC LIMIT 100
                """).fetchall()
            readings = [dict(row, alert=bool(row["alert"])) for row in rows]
            self.reply_json(HTTPStatus.OK, {"readings": readings})
        else:
            self.reply_json(HTTPStatus.NOT_FOUND, {"error": "Page not found."})

    def do_POST(self):
        if urlsplit(self.path).path != "/api/readings":
            self.reply_json(HTTPStatus.NOT_FOUND, {"error": "Page not found."})
            return

        try:
            length = int(self.headers.get("Content-Length", "0"))
            if not 1 <= length <= MAX_BODY_BYTES:
                raise ValueError("Expected a JSON body under 1 KB.")
            values = validate_reading(json.loads(self.rfile.read(length)))
        except (ValueError, TimeoutError) as error:
            self.reply_json(HTTPStatus.BAD_REQUEST, {"error": str(error)})
            return

        received_at = datetime.now(timezone.utc).isoformat(timespec="seconds")
        try:
            with closing(sqlite3.connect(self.server.database, timeout=0.5)) as db, db:
                result = db.execute("""
                    INSERT INTO readings (
                        device, boot, sequence, uptime_ms, temperature_c,
                        humidity_pct, alert, received_at
                    ) VALUES (?, ?, ?, ?, ?, ?, ?, ?)
                    ON CONFLICT (device, boot, sequence) DO NOTHING
                """, (*values, received_at))
        except sqlite3.OperationalError:
            self.reply_json(HTTPStatus.SERVICE_UNAVAILABLE, {"error": "Database temporarily unavailable."})
            return

        status = HTTPStatus.CREATED if result.rowcount else HTTPStatus.OK
        self.reply_json(status, {"accepted": True, "duplicate": result.rowcount == 0})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1", help="Use 0.0.0.0 for a physical ESP32 on your LAN.")
    parser.add_argument("--port", type=int, default=8000)
    parser.add_argument("--db", type=Path, default=DEFAULT_DATABASE)
    args = parser.parse_args()

    init_database(args.db)
    with DashboardServer((args.host, args.port), args.db) as server:
        print(f"Dashboard: http://127.0.0.1:{server.server_port}", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
