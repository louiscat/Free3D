#pragma once

#include <string>

#include "params.h"

namespace free3d {

// 返回内置的通用零件识别 prompt（前端设置面板展示用）
std::string builtin_part_prompt();

// 图像 → Plate：调用 DeepSeek 视觉模型读图，返回结构化参数
// image_path: 本地图像路径
// api_key / model / base_url: API 配置（base_url 默认 https://api.deepseek.com）
bool image_to_plate(const std::string& image_path,
                    const std::string& api_key,
                    const std::string& model,
                    const std::string& base_url,
                    Plate* out,
                    std::string* err = nullptr);

// 图像 → PinHeader（排针）
bool image_to_pinheader(const std::string& image_path,
                        const std::string& api_key,
                        const std::string& model,
                        const std::string& base_url,
                        PinHeader* out,
                        std::string* err = nullptr);

// 图像 → 通用 Part（积木清单）：自动把任意零件分解成基体 + 加减积木 + 阵列 + 倒角
// custom_prompt 非空时替代内置 prompt（用户自定义识别指令）
bool image_to_part(const std::string& image_path,
                   const std::string& api_key,
                   const std::string& model,
                   const std::string& base_url,
                   Part* out,
                   const std::string& custom_prompt = "",
                   std::string* err = nullptr);

// 多图 → 通用 Part：多页（如 PDF 各页）中自动找图纸页并识别
bool image_to_part_multi(const std::vector<std::string>& image_paths,
                         const std::string& api_key,
                         const std::string& model,
                         const std::string& base_url,
                         Part* out,
                         const std::string& custom_prompt = "",
                         std::string* err = nullptr);

// 几何实体文本（DXF 提取的线/圆/弧/文字坐标）→ 通用 Part：AI 剔除干扰、理解三视图
bool geometry_to_part(const std::string& geometry_text,
                      const std::string& api_key,
                      const std::string& model,
                      const std::string& base_url,
                      Part* out,
                      const std::string& custom_prompt = "",
                      std::string* err = nullptr);

}  // namespace free3d
