#include "spiffs.h"
#include "spiffs_nucleus.h"
_Static_assert(_Alignof(spiffs_page_ix)==2, "SDK page index alignment");
_Static_assert(sizeof(spiffs_stat)==48 && offsetof(spiffs_stat,pix)==10 && offsetof(spiffs_stat,name)==12 && offsetof(spiffs_stat,meta)==44, "IDF 4.4.7 SPIFFS stat ABI");
_Static_assert(sizeof(spiffs_page_object_ix_header)==49, "SPIFFS disk format");
#if defined(__XTENSA__)
#include "esp_idf_version.h"
_Static_assert(ESP_IDF_VERSION == ESP_IDF_VERSION_VAL(4,4,7), "Requalify local SPIFFS when changing IDF");
_Static_assert(sizeof(spiffs)==116 && sizeof(spiffs_config)==32 && sizeof(spiffs_fd)==48, "IDF 4.4.7 SPIFFS ABI");
#endif
