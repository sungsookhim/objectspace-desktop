/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
#include "OsdShredder.h"

#include "osd_classes.h"

char *OsdShredder__osdclsQueryTitle(osdo_object *self)
{
    (void)self;
    return osd_strdup("Shredder");
}
