// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "calc/Construction.h"

class QWidget;

namespace tbh::app {
bool editFillerStock(QWidget *parent,const Library &library,Units units,calc::ConstructionOptions &options);
void loadPreferredFillerStock(calc::ConstructionOptions &options);
}
