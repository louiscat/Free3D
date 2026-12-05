#pragma once

#include <string>

#include "params.h"

namespace free3d {

// DXF 文本 → Plate（识别外轮廓、孔、厚度标注；外轮廓自动归一化到原点）
Plate dxf_to_plate(const std::string& dxf);

// DXF 文本 → Part（解析 FREE3D 参数标注，恢复积木清单）
Part dxf_to_part(const std::string& dxf);

// DXF 文本 → 几何实体文本描述（喂给 AI 识别用，含线/圆/弧/文字坐标）
std::string dxf_to_geometry_text(const std::string& dxf);

// 文件（DXF 或 DWG）→ 几何实体文本描述（自动按扩展名选读取器）
std::string file_to_geometry_text(const std::string& path);

}  // namespace free3d
