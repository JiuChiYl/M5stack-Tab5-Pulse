"""Restart a Tab5 P4 left in the ROM downloader after a successful flash (esptool 4.x)."""
import argparse
import esptool

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("-p", "--port", required=True)
args = parser.parse_args()
chip = esptool.detect_chip(args.port)
try:
    if chip.CHIP_NAME != "ESP32-P4":
        raise SystemExit("Expected ESP32-P4, refusing to reset a different chip.")
    chip = chip.run_stub()
    chip.watchdog_reset()
finally:
    chip._port.close()
