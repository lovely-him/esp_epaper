/**
 * @file epaper_registry.c
 * @brief 面板 → 控制器、名字 → 面板，两件事的唯一实现处。
 *
 * 加一块面板：在 `src/panels/` 新建该型号自己的文件并在下面加一行；
 * 不同面板的初始化 / OTP / LUT 刷新配置互不复用。
 */

#include "epaper_registry.h"

#include <string.h>

#include "controllers/ssd16xx.h"
#include "panels/gdem0213b74wt.h"
#include "panels/gdey0154d67.h"

/** 内置面板表：加屏只动这里 + panels/ */
static const epd_panel_desc_t *const k_panels[] = {
    &epd_panel_gdey0154d67,
    &epd_panel_gdem0213b74wt,
};

const epd_ctrl_ops_t *epd_registry_ctrl_for(const epd_panel_desc_t *panel)
{
    if (panel == NULL) {
        return NULL;
    }

    return &ssd16xx_ops;
}

const epd_panel_desc_t *epd_registry_panel_find(const char *name)
{
    if (name == NULL) {
        return NULL;
    }
    for (size_t i = 0; i < sizeof(k_panels) / sizeof(k_panels[0]); i++) {
        if (k_panels[i]->name != NULL && strcmp(k_panels[i]->name, name) == 0) {
            return k_panels[i];
        }
    }
    return NULL;
}
