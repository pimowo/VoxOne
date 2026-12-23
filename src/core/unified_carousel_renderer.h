#ifndef VOXONE_UNIFIED_CAROUSEL_RENDERER_H
#define VOXONE_UNIFIED_CAROUSEL_RENDERER_H

#include <stddef.h>
#include <stdint.h>

#include "options.h"
#include "carousel_marquee.h"
#include "display_scroll.h"
#include "../displays/dspcore.h"
#include "../displays/widgets/widgets.h"

#if DSP_MODEL != DSP_DUMMY

struct UnifiedCarouselLayout {
  WidgetConfig header;
  WidgetConfig item;
  WidgetConfig counter;
  WidgetConfig playing;
  uint16_t itemWidth;
};

struct UnifiedCarouselTheme {
  uint16_t background;
  uint16_t headerForeground;
  uint16_t headerBackground;
  uint16_t itemForeground;
  uint16_t itemBackground;
  uint16_t footerForeground;
};

using UnifiedCarouselItemFormatter =
    void (*)(void* context, uint16_t index, char* output, size_t outputSize);
using UnifiedCarouselActiveItem =
    bool (*)(void* context, uint16_t index);

struct UnifiedCarouselModel {
  UnifiedCarouselModel() = default;
  UnifiedCarouselModel(const char* headerValue, const char* itemValue,
                       const char* emptyValue, uint16_t selectedValue,
                       uint16_t totalValue, bool playingValue,
                       bool editingValue, void* contextValue,
                       UnifiedCarouselItemFormatter formatterValue,
                       UnifiedCarouselActiveItem activeValue,
                       bool marqueeValue,
                       const char* footerValue = nullptr,
                       const char* rightValue = nullptr,
                       const char* middleRightValue = nullptr,
                       bool totalKnownValue = true,
                       bool noPauseValue = false,
                       const char* topRightValue = nullptr)
      : header(headerValue), item(itemValue), emptyText(emptyValue),
        selected(selectedValue), total(totalValue), playing(playingValue),
        editing(editingValue), itemContext(contextValue),
        formatItem(formatterValue), itemIsActive(activeValue),
        marqueeItem(marqueeValue), footerText(footerValue),
        rightText(rightValue), middleRightText(middleRightValue),
        totalKnown(totalKnownValue), noPause(noPauseValue),
        topRightText(topRightValue) {}
  const char* header;
  const char* item;
  const char* emptyText;
  uint16_t selected;
  uint16_t total;
  bool playing;
  bool editing;
  void* itemContext;
  UnifiedCarouselItemFormatter formatItem;
  UnifiedCarouselActiveItem itemIsActive;
  bool marqueeItem;
  const char* footerText = nullptr;
  const char* rightText = nullptr;
  const char* middleRightText = nullptr;
  bool totalKnown = true;
  bool noPause = false;
  const char* topRightText = nullptr;
};

class UnifiedCarouselRenderer {
 public:
  void render(const UnifiedCarouselLayout& layout,
              const UnifiedCarouselTheme& theme,
              const UnifiedCarouselModel& model);
  void loop(const UnifiedCarouselLayout& layout,
            const UnifiedCarouselTheme& theme,
            const UnifiedCarouselModel& model);

 private:
  voxone::carousel::MarqueeState marquee_{};
  voxone::display_scroll::ScrollGroupEngine sourceScroll_{};
  uint32_t sourceRevision_ = 0;
  bool sourceNeedsScroll_ = false;
  uint16_t sourceCycle_ = 0;
  char marqueeText_[160]{};
};

class UnifiedCarouselWidget : public Widget {
 public:
  void init(const UnifiedCarouselLayout& layout,
            const UnifiedCarouselTheme& theme);
  void setTheme(const UnifiedCarouselTheme& theme);
  void setModel(const UnifiedCarouselModel& model);

 private:
  UnifiedCarouselLayout layout_{};
  UnifiedCarouselTheme theme_{};
  char header_[192]{};
  char item_[160]{};
  char emptyText_[48]{};
  char footerText_[96]{};
  char rightText_[24]{};
  char middleRightText_[24]{};
  char topRightText_[24]{};
  uint16_t selected_ = 0;
  uint16_t total_ = 0;
  bool playing_ = false;
  bool editing_ = false;
  void* itemContext_ = nullptr;
  UnifiedCarouselItemFormatter formatItem_ = nullptr;
  UnifiedCarouselActiveItem itemIsActive_ = nullptr;
  bool marqueeItem_ = false;
  bool hasFooterText_ = false;
  bool hasRightText_ = false;
  bool hasMiddleRightText_ = false;
  bool hasTopRightText_ = false;
  bool totalKnown_ = true;
  bool noPause_ = false;
  UnifiedCarouselRenderer renderer_{};

  void loop() override;
  void _draw() override;
  void _clear() override;
};

#endif

#endif
