# GCC ile derleme (arm-none-eabi-gcc). Keil kullanimi icin README'ye bakin.
#   make            -> build/thermal_monitor.elf / .hex / .bin
#   make flash      -> st-flash ile yukleme (stlink araclari gerekli)
#   make BUZZER_TEST=1  -> sadece buzzer test yazilimi
TARGET  = thermal_monitor
BUILD   = build
CC      = arm-none-eabi-gcc
OBJCOPY = arm-none-eabi-objcopy
SIZE    = arm-none-eabi-size

MCU     = -mcpu=cortex-m3 -mthumb
CFLAGS  = $(MCU) -O1 -Wall -ffunction-sections -fdata-sections -DSTM32F103xB -IInc
ifeq ($(BUZZER_TEST),1)
CFLAGS += -DBUZZER_TEST
endif
LDFLAGS = $(MCU) -TSTM32F103C8Tx_FLASH.ld -specs=nano.specs -specs=nosys.specs -Wl,--gc-sections -Wl,-Map=$(BUILD)/$(TARGET).map

SRC = Src/main.c Src/tft.c
ASM = startup/startup_stm32f103xb.s
OBJ = $(addprefix $(BUILD)/,$(notdir $(SRC:.c=.o))) $(BUILD)/startup.o

all: $(BUILD)/$(TARGET).hex $(BUILD)/$(TARGET).bin
	$(SIZE) $(BUILD)/$(TARGET).elf

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/%.o: Src/%.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/startup.o: $(ASM) | $(BUILD)
	$(CC) $(MCU) -c $< -o $@

$(BUILD)/$(TARGET).elf: $(OBJ)
	$(CC) $(OBJ) $(LDFLAGS) -o $@

$(BUILD)/$(TARGET).hex: $(BUILD)/$(TARGET).elf
	$(OBJCOPY) -O ihex $< $@

$(BUILD)/$(TARGET).bin: $(BUILD)/$(TARGET).elf
	$(OBJCOPY) -O binary $< $@

flash: $(BUILD)/$(TARGET).bin
	st-flash --reset write $< 0x08000000

clean:
	rm -rf $(BUILD)

.PHONY: all flash clean
