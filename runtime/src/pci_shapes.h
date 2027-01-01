// The pictures of the reticle: every part (center, inner region, outer region) has its own shape, freely combined. Only polygons come out of here, so that the game (pci_draw.inc)
// and the settings page (frontend_pci.inc) draw the very same thing. What counts at the plate is the region itself, whatever its picture is.
#pragma once
#include "pci_model.h"
#include <cstdint>
#include <string>
#include <vector>
struct PciInk { std::vector<std::vector<float>> poly; float a = 1; };      // x y pairs around the reticle's middle, y downward, one mask for all of them
struct PciSize { float rx = 0, ry = 0, gap = 0, sx[3] = {}, sy[3] = {}, up = 0, down = 0, show[3] = {1, 1, 1}, line = 1; bool left = false; };      // a region's halves (gap: how far its upper and lower half are apart), the sweet spots
enum { PCI_CENTER, PCI_INNER, PCI_OUTER };
const std::vector<std::string>& pci_shape_names(int part);              // 0 is always Off
std::vector<PciInk> pci_ink(int part, int shape, const PciSize& s, float fat);      // fat: so much larger on every side (the dark edge under it)
PciSize pci_size(const PciShape& z, int part, float x, float y, float line, float center);      // x y: one inch in the caller's units; center: how large the center is drawn, 1 as it counts
struct PciPreset { const char* name; int shape[3]; };
const std::vector<PciPreset>& pci_presets();
uint32_t pci_color(int k, uint32_t school);                             // 0 white .. 6 orange, 7 the school's, 8 the own one
