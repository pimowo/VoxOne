/*************************************************************************************
    SSD1322 256x64: V-Tom geometry adapted to VoxOne widgets.
    VaraiTamas/yoRadio commit 09024d70537044b67e67efcbc5800cb67f0b4fa2.
    Source: yoRadio/src/displays/conf/displaySSD1322conf.h (GPL-3.0).
*************************************************************************************/

#ifndef VOXONE_DISPLAY_SSD1322_CONF_H
#define VOXONE_DISPLAY_SSD1322_CONF_H

#include "../ssd1322_layout.h"

#define DSP_WIDTH       256
#define TFT_FRAMEWDT    1
#define MAX_WIDTH       DSP_WIDTH-TFT_FRAMEWDT*2

#define HIDE_IP
#define HIDE_RSSI
#define HIDE_VOLBAR
#define HIDE_VOL
#define HIDE_VU
//#define HIDE_TITLE2

#define bootLogoTop     8

/* SROLLS  */                            /* {{ left, top, fontsize, align }, buffsize, width, scrolldelay, scrolldelta, scrolltime } */
using voxone::ssd1322_layout::meta;
using voxone::ssd1322_layout::title1;
using voxone::ssd1322_layout::title2;
using voxone::ssd1322_layout::playlist;
using voxone::ssd1322_layout::apTitle;
using voxone::ssd1322_layout::apSettings;
static const ScrollConfig& metaConf = meta;
static const ScrollConfig& title1Conf = title1;
static const ScrollConfig& title2Conf = title2;
static const ScrollConfig& playlistConf = playlist;
static const ScrollConfig& apTitleConf = apTitle;
static const ScrollConfig& apSettConf = apSettings;

/* BACKGROUNGC9106DS  */                       /* {{ left, top, fontsize, align }, width, height, outlined } */
static const FillConfig& metaBGConf = voxone::ssd1322_layout::metaBackground;
static const FillConfig& metaBGConfInv =
    voxone::ssd1322_layout::metaBackgroundInverse;
static const FillConfig& volbarConf = voxone::ssd1322_layout::volumeBar;
static const FillConfig& playlBGConf =
    voxone::ssd1322_layout::playlistBackground;

/* WIDGETS  */                           /* { left, top, fontsize, align } */
static const WidgetConfig& bootstrConf = voxone::ssd1322_layout::bootString;
static const WidgetConfig& bitrateConf = voxone::ssd1322_layout::bitrate;
static const WidgetConfig& voltxtConf = voxone::ssd1322_layout::volumeText;
static const WidgetConfig& iptxtConf = voxone::ssd1322_layout::ipText;
static const WidgetConfig& rssiConf = voxone::ssd1322_layout::rssi;
static const WidgetConfig& numConf = voxone::ssd1322_layout::number;
static const WidgetConfig& apNameConf = voxone::ssd1322_layout::apName;
static const WidgetConfig& apName2Conf = voxone::ssd1322_layout::apName2;
static const WidgetConfig& apPassConf =
    voxone::ssd1322_layout::apPasswordWidget;
static const WidgetConfig& apPass2Conf =
    voxone::ssd1322_layout::apPassword2Widget;
static const WidgetConfig& clockConf = voxone::ssd1322_layout::clock;
static const WidgetConfig& vuConf = voxone::ssd1322_layout::vu;
static const WidgetConfig& bootWdtConf = voxone::ssd1322_layout::bootWatchdog;
static const ProgressConfig& bootPrgConf = voxone::ssd1322_layout::bootProgress;

/* BANDS  */                             /* { onebandwidth, onebandheight, bandsHspace, bandsVspace, numofbands, fadespeed } */
static const VUBandsConfig& bandsConf = voxone::ssd1322_layout::bands;

/* STRINGS  */
const char         numtxtFmt[]    PROGMEM = "%d";
const char           rssiFmt[]    PROGMEM = "%d";
const char          iptxtFmt[]    PROGMEM = "%s";
const char         voltxtFmt[]    PROGMEM = "V:%d";
const char        bitrateFmt[]    PROGMEM = "%d kBs";

/* MOVES  */                             /* { left, top, width } */
static const MoveConfig& clockMove = voxone::ssd1322_layout::clockMove;

#endif
