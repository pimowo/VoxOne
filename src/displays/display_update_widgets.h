#ifndef VOXONE_DISPLAY_UPDATE_WIDGETS_H
#define VOXONE_DISPLAY_UPDATE_WIDGETS_H

#include "../core/options.h"

#if DSP_MODEL != DSP_DUMMY

#include "Arduino.h"
#include "../core/update_bar_render_state.h"
#include "dspcore.h"
#include "widgets/widgets.h"

#if VOXONE_DISPLAY_COMPILES_SMALL_OLED
#include "conf/player128x64conf.h"
#endif

#if VOXONE_DISPLAY_PROFILE == VOXONE_DISPLAY_PROFILE_ST7789_284X76
#include "../core/config.h"
#include "../core/st7789_284x76_layout.h"
#endif

extern DspCore dsp;

#if VOXONE_DISPLAY_COMPILES_SMALL_OLED
class Oled128x64UpdateProgressWidget : public Widget {
 public:
  Oled128x64UpdateProgressWidget()
      : bar_(update128x64::barInteriorWidth,
             update128x64::indeterminateWidth,
             update128x64::indeterminateStep) {
    Widget::init({update128x64::barLeft, update128x64::barTop, 1, WA_LEFT},
                 WHITE, BLACK);
  }

  void setProgress(UpdateDisplayProgress progress, uint32_t acquisition) {
    if (acquisition != acquisition_) {
      acquisition_ = acquisition;
      bar_.reset();
    } else if (progress.determinate == progress_.determinate &&
               progress.percent == progress_.percent) return;
    progress_ = progress;
    if (_active) render(bar_.apply(progress_));
  }

  void loop() override {
    if (!_active || progress_.determinate) return;
    const uint32_t now = millis();
    if (static_cast<uint32_t>(now - lastStepMs_) < 100) return;
    lastStepMs_ = now;
    render(bar_.step());
  }

 private:
  UpdateDisplayProgress progress_{};
  UpdateBarRenderState bar_;
  uint32_t acquisition_ = 0;
  uint32_t lastStepMs_ = 0;

  void _draw() override {
    if (!_active) return;
    bar_.reset();
    render(bar_.apply(progress_));
  }

  void render(const UpdateBarRenderDelta& delta) {
    const uint16_t innerLeft = update128x64::barLeft + update128x64::barInset;
    const uint16_t innerTop = update128x64::barTop + update128x64::barInset;
    if (delta.reset) {
      dsp.fillRect(update128x64::barLeft, update128x64::barTop,
                   update128x64::barWidth, update128x64::barHeight, BLACK);
      dsp.drawRect(update128x64::barLeft, update128x64::barTop,
                   update128x64::barWidth, update128x64::barHeight, WHITE);
    }
    if (delta.clearWidth)
      dsp.fillRect(innerLeft + delta.clearX, innerTop, delta.clearWidth,
                   update128x64::barInteriorHeight, BLACK);
    if (delta.fillWidth)
      dsp.fillRect(innerLeft + delta.fillX, innerTop, delta.fillWidth,
                   update128x64::barInteriorHeight, WHITE);
  }
};
#endif

#if VOXONE_DISPLAY_PROFILE == VOXONE_DISPLAY_PROFILE_ST7789_284X76
class St7789UpdateProgressWidget : public Widget {
 public:
  St7789UpdateProgressWidget()
      : bar_(st7789_284x76::updateBarInteriorWidth,
             st7789_284x76::updateIndeterminateWidth,
             st7789_284x76::updateIndeterminateStep) {
    Widget::init({st7789_284x76::updateBarLeft,
                  st7789_284x76::updateBarTop, 1, WA_LEFT},
                 config.theme.volbarin, config.theme.background);
  }

  void setProgress(UpdateDisplayProgress progress, uint32_t acquisition) {
    if (acquisition != acquisition_) {
      acquisition_ = acquisition;
      bar_.reset();
    } else if (progress.determinate == progress_.determinate &&
               progress.percent == progress_.percent) return;
    progress_ = progress;
    if (_active) render(bar_.apply(progress_));
  }

  void loop() override {
    if (!_active || progress_.determinate) return;
    const uint32_t now = millis();
    if (static_cast<uint32_t>(now - lastStepMs_) < 100) return;
    lastStepMs_ = now;
    render(bar_.step());
  }

 private:
  UpdateDisplayProgress progress_{};
  UpdateBarRenderState bar_;
  uint32_t acquisition_ = 0;
  uint32_t lastStepMs_ = 0;

  void _draw() override {
    if (!_active) return;
    bar_.reset();
    render(bar_.apply(progress_));
  }

  void render(const UpdateBarRenderDelta& delta) {
    const uint16_t innerLeft = st7789_284x76::updateBarLeft +
                               st7789_284x76::updateBarInset;
    const uint16_t innerTop = st7789_284x76::updateBarTop +
                              st7789_284x76::updateBarInset;
    if (delta.reset) {
      dsp.fillRect(st7789_284x76::updateBarLeft, st7789_284x76::updateBarTop,
                   st7789_284x76::updateBarWidth,
                   st7789_284x76::updateBarHeight, config.theme.background);
      dsp.drawRect(st7789_284x76::updateBarLeft, st7789_284x76::updateBarTop,
                   st7789_284x76::updateBarWidth,
                   st7789_284x76::updateBarHeight, config.theme.div);
    }
    if (delta.clearWidth)
      dsp.fillRect(innerLeft + delta.clearX, innerTop, delta.clearWidth,
                   st7789_284x76::updateBarInteriorHeight,
                   config.theme.background);
    if (delta.fillWidth)
      dsp.fillRect(innerLeft + delta.fillX, innerTop, delta.fillWidth,
                   st7789_284x76::updateBarInteriorHeight,
                   config.theme.volbarin);
  }
};
#endif

#if VOXONE_DISPLAY_PROFILE == VOXONE_DISPLAY_PROFILE_ST7796_480X320
class St7796UpdateProgressWidget : public Widget {
 public:
  St7796UpdateProgressWidget() {
    Widget::init({60, 190, 1, WA_LEFT}, 0xFFFF, 0x0000);
  }

  void setProgress(UpdateDisplayProgress progress, uint32_t acquisition) {
    if (acquisition != acquisition_) {
      acquisition_ = acquisition;
      bar_.reset();
    } else if (progress.determinate == progress_.determinate &&
               progress.percent == progress_.percent) return;
    progress_ = progress;
    if (_active) render(bar_.apply(progress_));
  }

  void loop() override {
    if (!_active || progress_.determinate) return;
    const uint32_t now = millis();
    if (static_cast<uint32_t>(now - lastStepMs_) < 100) return;
    lastStepMs_ = now;
    render(bar_.step());
  }

 private:
  UpdateDisplayProgress progress_{};
  UpdateBarRenderState bar_{};
  uint32_t acquisition_ = 0;
  uint32_t lastStepMs_ = 0;

  void _draw() override {
    if (!_active) return;
    bar_.reset();
    render(bar_.apply(progress_));
  }

  void render(const UpdateBarRenderDelta& delta) {
    if (delta.reset) {
      dsp.fillRect(60, 190, 360, 22, 0x0000);
      dsp.drawRect(60, 190, 360, 22, 0xFFFF);
    }
    if (delta.clearWidth)
      dsp.fillRect(62 + delta.clearX, 192, delta.clearWidth, 18, 0x0000);
    if (delta.fillWidth)
      dsp.fillRect(62 + delta.fillX, 192, delta.fillWidth, 18, 0x07FF);
  }
};
#endif

#endif  // DSP_MODEL != DSP_DUMMY

#endif  // VOXONE_DISPLAY_UPDATE_WIDGETS_H
