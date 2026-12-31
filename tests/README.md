# PC tests

Runs parts of the real firmware sources on a PC, against an SD card in memory whose faults can be
switched on (full card, unreadable file). No Tracker needed.

```bash
sudo apt install g++-multilib   # once: the tests build as 32-bit, like the firmware
make -C tests test
```

These tests cover logic only. Timing, screens and audio still need checking on hardware.
