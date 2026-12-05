#pragma once

#include <string>

#include "params.h"

namespace free3d {

// 参数 → DXF 文本（二维投影：外轮廓 + 孔 + 厚度文字标注）
// 人工可在 QCAD/AutoCAD 中检查、修改后另存，再走 dxf_in 读回
std::string plate_to_dxf(const Plate& p);

// 通用零件（积木清单）→ DXF（俯视投影 + 每个积木的参数文字标注）
std::string part_to_dxf(const Part& p);

}  // namespace free3d
