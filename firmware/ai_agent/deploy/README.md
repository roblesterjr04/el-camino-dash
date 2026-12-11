# Module power lines: ALIVE (pin 29) and SHUTDOWN_REQ (pin 31)

The AI card's ESP32 powers the compute module and switches it off (`docs/hardware/ai_card.md`, Power sequence). At key-off it
sends SHUTDOWN over the serial link **and** raises SHUTDOWN_REQ, keeps the card powered (its own latch), and waits up to 20 s
for ALIVE to fall. It cuts the module's 5 V **1 s after ALIVE falls** (or at the 20 s limit). So the two lines must be:

| Line | Header pin (Pi map) | Must do |
| --- | --- | --- |
| ALIVE (module → card) | 29 (BCM GPIO5 on a Pi) | High from early boot. Low **only at the final power-off**, after every filesystem is unmounted or read-only. Not when the agent stops |
| SHUTDOWN_REQ (card → module) | 31 (BCM GPIO6 on a Pi) | High = "power off now", acted on by the kernel, so it works even when the agent is hung. 100k pull-down on the card |

The agent (`elc_ai`) answers the serial SHUTDOWN with `systemctl poweroff` and leaves ALIVE alone on that path. The kernel
handles both lines; `[gpio]` in the config stays empty.

## Raspberry Pi (and Pi-compatible boards that read `config.txt`)

In `/boot/firmware/config.txt`:

```
# ALIVE: high from boot, driven low by the kernel at the final power-off
dtoverlay=gpio-poweroff,gpiopin=5,active_low=1
# SHUTDOWN_REQ: a power key, active high, pulled down
dtoverlay=gpio-shutdown,gpio_pin=6,active_low=0,gpio_pull=down
```

A Pi halts with its 3.3 V rail still up, so ALIVE has to be driven low by `gpio-poweroff`.

## Radxa Zero 3W and other Rockchip boards with a PMIC

When the PMIC switches the board off it also drops the 3.3 V rail on the header, and the card's 100k pull-down takes ALIVE low.
So ALIVE can simply be a GPIO **hogged high** from boot. [`elc-ai-power-rockchip.dts`](elc-ai-power-rockchip.dts) is a template
for that hog plus a `gpio-keys` power key on SHUTDOWN_REQ. The pin numbers in it are **placeholders**. Fill them in from the
module's 40-pin pinout (which RK3566 GPIO bank and pin are on header pins 29 and 31), build it with `dtc -@ -I dts -O dtb`,
and enable it the way the module's image loads overlays (Radxa: `rsetup`, or `/boot/extlinux` / `/boot/dtbo`).

The power key needs logind's default `HandlePowerKey=poweroff` (`/etc/systemd/logind.conf`).

## Check before the module goes in the car

With the module on the bench, a meter or scope on header pins 29 and 31 (ground on pin 30):

1. Boot: pin 29 rises to 3.3 V within a few seconds of power-on, before the agent starts.
2. `sudo systemctl stop elc-ai`: pin 29 **stays high**.
3. `sudo poweroff`: pin 29 stays high through the shutdown messages and falls only at the very end ("reboot: Power down").
   `gpio-poweroff` pulses the line low / high / low about 100 ms apart; the card waits for 1 s of low.
4. Boot again, then pull pin 31 to 3.3 V through 1k: the module powers off cleanly (the same as step 3).
