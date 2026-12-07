# STM32 Digital Metronome

A digital metronome implemented in C using the STM32 HAL library. The system generates periodic beats based on a configurable tempo and provides synchronized visual and audible feedback through an onboard LED and an external buzzer.

| Item | Description |
|---|---|
| Development Board | STM32 B-L475E-IOT01A1 |
| Development Environment | STM32CubeIDE |
| Programming Language | C |
| Firmware Library | STM32 HAL |
| Timer Peripheral | TIM6 |

---

# 1. User Guide

## 1.1 Hardware Requirements

- STM32 B-L475E-IOT01A1 Discovery Kit
- External active-low buzzer module
- USB cable for programming and power supply

## 1.2 Hardware Connections

Connect the external buzzer module to the STM32 board:

| Buzzer Module | STM32 Board |
|---|---|
| VCC | Compatible power supply |
| GND | GND |
| Signal | Arduino D7 |

The buzzer module uses an active-low trigger:

- **GPIO LOW:** Buzzer ON
- **GPIO HIGH:** Buzzer OFF

Make sure the buzzer's operating voltage is compatible with the module and board.

## 1.3 Tempo Configuration

The metronome tempo is configured in `main.c`:

```c
#define METRONOME_BPM       60U

#define METRONOME_MIN_BPM   40U
#define METRONOME_MAX_BPM   240U

#define BUZZER_PULSE_MS     80U
```

| Parameter | Description | Default |
|---|---|---|
| `METRONOME_BPM` | Metronome tempo | 60 BPM |
| `METRONOME_MIN_BPM` | Minimum supported tempo | 40 BPM |
| `METRONOME_MAX_BPM` | Maximum supported tempo | 240 BPM |
| `BUZZER_PULSE_MS` | Buzzer activation duration | 80 ms |

To change the tempo:

1. Open `main.c` in STM32CubeIDE.
2. Modify `METRONOME_B
