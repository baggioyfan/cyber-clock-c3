#ifndef CLOCK_LGFX_SETUP_H
#define CLOCK_LGFX_SETUP_H
// ---------------------------------------------------------------------------
// LovyanGFX configuration for the 240x240 ST7789 panel on an ESP32-C3 SuperMini.
//
//   SCLK GPIO6 / MOSI GPIO7 / DC GPIO4 / CS GPIO5
//   RST tie to 3V3   (PIN_TFT_RST stays -1)
//   BLK tie to 3V3   (PIN_TFT_BLK stays -1)
//
// Identical to the aquarium build on purpose: one wiring, two firmwares.
//
// If you later free a GPIO and wire BLK to it, set PIN_TFT_BLK and the face
// will start honouring clockBrightness() (PWM) - no other change needed.
// ---------------------------------------------------------------------------
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#ifndef PIN_TFT_SCLK
#define PIN_TFT_SCLK 6
#endif
#ifndef PIN_TFT_MOSI
#define PIN_TFT_MOSI 7
#endif
#ifndef PIN_TFT_DC
#define PIN_TFT_DC    4
#endif
#ifndef PIN_TFT_CS
#define PIN_TFT_CS    5
#endif
#define PIN_TFT_RST  -1
#define PIN_TFT_BLK  -1

// The panel is rated for 80MHz and the aquarium build runs there happily.
#define TFT_SPI_FREQ 80000000

class LGFX : public lgfx::LGFX_Device {
    lgfx::Panel_ST7789 _panel;
    lgfx::Bus_SPI      _bus;

public:
    LGFX()
    {
        {
            auto cfg = _bus.config();
            cfg.spi_host    = SPI2_HOST;
            cfg.spi_mode    = 0;
            cfg.freq_write  = TFT_SPI_FREQ;
            cfg.freq_read   = 16000000;
            cfg.spi_3wire   = false;
            cfg.use_lock    = true;
            cfg.dma_channel = SPI_DMA_CH_AUTO;
            cfg.pin_sclk = PIN_TFT_SCLK;
            cfg.pin_mosi = PIN_TFT_MOSI;
            cfg.pin_miso = -1;
            cfg.pin_dc   = PIN_TFT_DC;
            _bus.config(cfg);
            _panel.setBus(&_bus);
        }
        {
            auto cfg = _panel.config();
            cfg.pin_cs   = PIN_TFT_CS;
            cfg.pin_rst  = PIN_TFT_RST;
            cfg.pin_busy = -1;
            cfg.panel_width     = 240;
            cfg.panel_height    = 240;
            cfg.offset_x        = 0;
            cfg.offset_y        = 0;
            cfg.offset_rotation = 0;
            cfg.readable        = false;
            cfg.invert          = true;
            cfg.rgb_order       = false;
            cfg.dlen_16bit      = false;
            cfg.bus_shared      = false;
            _panel.config(cfg);
        }
        setPanel(&_panel);
    }
};

#endif // CLOCK_LGFX_SETUP_H
