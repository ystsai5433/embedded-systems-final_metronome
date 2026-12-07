# STM32 Metronome

A metronome implemented in C using the STM32 HAL library. The system generates periodic beats based on a configurable tempo and provides synchronized visual and audible feedback through an onboard LED and an external buzzer.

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
2. Modify `METRONOME_BPM` to the desired value.
3. Ensure the value is within the supported range (40–240 BPM).
4. Rebuild and flash the firmware.

The current implementation uses compile-time tempo configuration.

## 1.4 Build and Run

1. Clone this repository:

   ```bash
   git clone https://github.com/ystsai5433/embedded-systems-final_metronome.git
   ```

2. Open STM32CubeIDE.
3. Import the repository root as an existing STM32 project.
4. Connect the external buzzer according to the hardware connection table.
5. Configure the desired BPM in `main.c`.
6. Build the project and flash the firmware to the board.
7. Run the firmware.

Once the firmware starts:

- The onboard LED toggles at every beat.
- The external buzzer produces a short sound at every beat.
- The beat interval is determined by the configured BPM.

---

# 2. Technical Overview

## 2.1 System Architecture

TIM6 serves as the primary beat scheduler. Each timer update event triggers an interrupt callback, which controls the LED and activates the buzzer.

The main loop handles buzzer deactivation without using blocking delays.

```mermaid
flowchart TD
    A["Configure BPM"] --> B["Calculate Timer Period"]
    B --> C["Configure TIM6 Auto-Reload"]
    C --> D["TIM6 Update Interrupt"]
    D --> E["Toggle Onboard LED"]
    D --> F["Activate Buzzer (GPIO LOW)"]
    F --> G["Record Buzzer Off Time"]
    G --> H["Main Loop Checks System Tick"]
    H --> I["Deactivate Buzzer (GPIO HIGH)"]
    I --> H
```

## 2.2 Timer Configuration

TIM6 is configured as a basic timer to generate periodic update interrupts.

| Parameter | Configuration |
|---|---|
| Timer | TIM6 |
| Prescaler (PSC) | 7999 |
| Counter Mode | Up-counting |
| Counter Frequency | 10 kHz |
| Auto-Reload Register (ARR) | Dynamically calculated |
| Interrupt | Update Event |

The system clock is configured to 80 MHz. With the APB1 prescaler set to 1, the TIM6 input clock is also 80 MHz.

The timer counter frequency is:

$$
f_{\text{counter}} =
\frac{80\,\text{MHz}}{7999+1}
= 10\,\text{kHz}
$$

The auto-reload register is dynamically updated according to the desired tempo.

## 2.3 BPM Calculation

The interval between consecutive beats is determined by BPM (Beats Per Minute).

$$
T_{\text{beat}} = \frac{60}{BPM}
$$

The required number of timer ticks per beat is:

$$
N_{\text{ticks}} =
\frac{f_{\text{counter}}\times 60}{BPM}
$$

Since the timer counts from 0 to ARR, the auto-reload register is configured as:

$$
ARR = N_{\text{ticks}} - 1
$$

The implementation uses 64-bit integer arithmetic with rounding to calculate the timer period.

It also validates the calculated period against the 16-bit TIM6 counter range before updating the auto-reload register.

## 2.4 Interrupt-Based Beat Generation

The `HAL_TIM_PeriodElapsedCallback()` function handles TIM6 update events.

On each timer interrupt:

1. The onboard LED toggles to indicate a beat.
2. The buzzer GPIO is driven LOW to activate the buzzer.
3. The expected buzzer deactivation time is recorded using `HAL_GetTick()`.
4. The main loop subsequently turns off the buzzer after the configured pulse duration.

This approach separates periodic beat generation from buzzer pulse-width control.

## 2.5 Non-Blocking Buzzer Control

Instead of using `HAL_Delay()` to control the buzzer duration, the system uses the HAL system tick to determine when the buzzer should be turned off.

The main loop checks whether the current system tick has reached the recorded deactivation time.

Once the deadline is reached, the GPIO is driven HIGH and the buzzer is deactivated.

This approach avoids blocking delays and keeps the main loop available for other operations.

The shared variables between the interrupt callback and the main loop are declared as `volatile`:

```c
static volatile uint32_t buzzer_off_tick = 0U;
static volatile uint8_t buzzer_active = 0U;
```

A short critical section is used to protect shared-state access between the interrupt callback and the main loop.

## 2.6 Low-Power Waiting

The main loop uses the `__WFI()` (Wait For Interrupt) instruction.

Rather than continuously polling the timer or executing unnecessary instructions, the CPU enters a low-power sleep state and resumes execution when an interrupt occurs, such as SysTick or TIM6.

This reduces unnecessary CPU activity while maintaining periodic beat generation.

---

# 3. Implementation Scope

The current implementation includes:

- Configurable tempo from 40 to 240 BPM
- Hardware timer-based beat generation using TIM6
- Interrupt-driven LED indication
- External active-low buzzer control
- Non-blocking buzzer pulse timing
- Low-power waiting using `__WFI()`

Runtime tempo adjustment through UART, display interfaces, selectable time signatures, and rhythm patterns are outside the scope of the current implementation.

---

**Project:** Embedded Systems Final Project  
**Repository:** [embedded-systems-final_metronome](https://github.com/ystsai5433/embedded-systems-final_metronome)
