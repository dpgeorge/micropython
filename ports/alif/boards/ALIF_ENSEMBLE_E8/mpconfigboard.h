#define MICROPY_HW_BOARD_NAME                   "Alif Ensemble E8 DevKit"
#define MICROPY_HW_MCU_NAME                     "AE822FA0E5597LS0"

#define MICROPY_HW_ENABLE_UART_REPL             (CORE_M55_HP)
#define MICROPY_HW_UART_REPL                    (4)
//#define MICROPY_HW_USB_MSC                      (1)
#define MICROPY_HW_ENABLE_HW_I2C                (1)

// ROMFS partitions
#define MICROPY_HW_ROMFS_ENABLE_PART0           (1)
#define MICROPY_HW_ROMFS_ENABLE_PART1           (CORE_M55_HP)

// CAN bus
#define MICROPY_PY_MACHINE_CAN                  (1)
#define MICROPY_HW_CAN1_NAME                    "CAN1"
#define MICROPY_HW_NUM_CAN                      (1)

// I2C buses
#define MICROPY_HW_I2C0_SCL                     (pin_P0_3)
#define MICROPY_HW_I2C0_SDA                     (pin_P0_2)
#define MICROPY_HW_I2C1_SCL                     (pin_P3_7)
#define MICROPY_HW_I2C1_SDA                     (pin_P3_6)
#define MICROPY_HW_I2C2_SCL                     (pin_P5_1)
#define MICROPY_HW_I2C2_SDA                     (pin_P5_0)
#define MICROPY_HW_I2C3_SCL                     (pin_P1_1)
#define MICROPY_HW_I2C3_SDA                     (pin_P1_0)

// SPI buses
#define MICROPY_HW_SPI0_MISO                    (pin_P1_0)
#define MICROPY_HW_SPI0_MOSI                    (pin_P1_1)
#define MICROPY_HW_SPI0_SCK                     (pin_P1_2)
#define MICROPY_HW_SPI1_MISO                    (pin_P2_4)
#define MICROPY_HW_SPI1_MOSI                    (pin_P2_5)
#define MICROPY_HW_SPI1_SCK                     (pin_P2_6)
#define MICROPY_HW_SPI2_MISO                    (pin_P4_2)
#define MICROPY_HW_SPI2_MOSI                    (pin_P4_3)
#define MICROPY_HW_SPI2_SCK                     (pin_P4_4)
#define MICROPY_HW_SPI3_MISO                    (pin_P12_4)
#define MICROPY_HW_SPI3_MOSI                    (pin_P12_5)
#define MICROPY_HW_SPI3_SCK                     (pin_P12_6)
#define MICROPY_HW_LPSPI0_MISO                  (pin_P7_4)
#define MICROPY_HW_LPSPI0_MOSI                  (pin_P7_5)
#define MICROPY_HW_LPSPI0_SCK                   (pin_P7_6)

// UART buses
#define MICROPY_HW_UART0_TX                     (pin_P0_1)
#define MICROPY_HW_UART0_RX                     (pin_P0_0)
#define MICROPY_HW_UART0_RTS                    (pin_P0_3)
#define MICROPY_HW_UART0_CTS                    (pin_P0_2)
#define MICROPY_HW_UART1_TX                     (pin_P0_5)
#define MICROPY_HW_UART1_RX                     (pin_P0_4)
#define MICROPY_HW_UART1_RTS                    (pin_P0_7)
#define MICROPY_HW_UART1_CTS                    (pin_P0_6)
#define MICROPY_HW_REPL_UART_TX                 (pin_P12_2)
#define MICROPY_HW_REPL_UART_RX                 (pin_P12_1)

// Murata Type 2FY (CYW55513) WLAN/BT config, only used if MICROPY_PY_NETWORK_CYW43 is enabled
#define CYW43_USE_SPI                           (0)
#define CYW43_CHIP_55500                        (1)
#define MICROPY_HW_CYW43_USE_WL_HOST_WAKE       (0) // set to 1 if WL_HOST_WAKE is connected to P1_7
#define CYW43_CHIPSET_FIRMWARE_INCLUDE_FILE     "lib/cyw43-driver/firmware/w55500A1_sdio_2fy_28_10_591_6_combined.h"
#define CYW43_WIFI_NVRAM_INCLUDE_FILE           "lib/cyw43-driver/firmware/wifi_nvram_2fy.h"
#define CYW43_BT_FIRMWARE_INCLUDE_FILE          "lib/cyw43-driver/firmware/cyw43_btfw_2fy_fcc.h"
#define CYW43_BT_UART_BAUDRATE_DOWNLOAD_FIRMWARE (3000000) // verified on this board, 4000000 does not work
#define CYW43_USE_OTP_MAC                       (1) // the module has its own WLAN and BT addresses
#define CYW43_USE_OTP_BDADDR                    (1)

// The M.2 adapter has 10uF on WL_REG_ON, and there's 10k in series to protect the level
// translator, so WL_REG_ON changes slowly.  At least 80ms off and 120ms on is needed.
#define CYW43_WL_REG_ON_OFF_MS                  (200)
#define CYW43_WL_REG_ON_STARTUP_MS              (200)

// Use larger lwIP buffers for better WiFi throughput
#define MICROPY_HW_LWIP_LARGE_BUFFERS           (1)

// Bluetooth config
#define MICROPY_HW_BLE_UART_ID                  (0)
#define MICROPY_HW_BLE_UART_BAUDRATE            (115200)

// This is used for alif.Flash() and USB MSC.
#define MICROPY_HW_FLASH_STORAGE_BASE_ADDR      (0)
#define MICROPY_HW_FLASH_STORAGE_BYTES          (128 * 1024 * 1024)
#define MICROPY_HW_FLASH_STORAGE_FS_BYTES       (32 * 1024 * 1024)
#define MICROPY_HW_FLASH_STORAGE_ROMFS_BYTES    (96 * 1024 * 1024)

#define MICROPY_BOARD_EARLY_INIT                board_early_init

void board_early_init(void);
