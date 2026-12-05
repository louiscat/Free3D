#pragma once

#include <string>

#include "params.h"

namespace free3d {

// 参数 → STEP 文件（OpenCascade 建模：外轮廓拉伸 + 布尔减孔）
// 成功返回 true，失败返回 false 并在 err 写入原因
bool plate_to_step(const Plate& p, const std::string& path, std::string* err = nullptr);

// 排针 → STEP（塑料座 + 贯穿方针，作为 compound 导出）
bool pinheader_to_step(const PinHeader& p, const std::string& path, std::string* err = nullptr);

// 通用零件（积木清单）→ STEP：按特征树执行加/减/阵列/倒角
bool part_to_step(const Part& p, const std::string& path, std::string* err = nullptr);

// STEP 文件 → OBJ（三角网格，供前端 Three.js 渲染）
bool step_to_obj(const std::string& step_path, const std::string& obj_path,
                 std::string* err = nullptr);

}  // namespace free3d
