#pragma once

#include <nlohmann/json.hpp>
#include <array>
#include <string>
#include <vector>

namespace free3d {

struct Part;  // 通用零件（积木清单），完整定义见文件末尾

// 一个通孔
struct Hole {
    double x = 0.0;         // 圆心 X
    double y = 0.0;         // 圆心 Y
    double diameter = 0.0;  // 孔径

    nlohmann::json to_json() const;
    static Hole from_json(const nlohmann::json& j);
};

// 圆周均布孔阵列（法兰螺栓孔）
struct BoltCircle {
    double pcd = 0.0;             // 节圆直径
    int count = 0;                // 孔数量
    double hole_diameter = 0.0;   // 孔径
    double start_angle_deg = 0.0; // 起始角度（度），0 = 沿 +X 轴

    nlohmann::json to_json() const;
    static BoltCircle from_json(const nlohmann::json& j);

    // 展开为独立的 Hole 列表（圆心在节圆上均布）
    std::vector<Hole> expand() const;
};

// 零件：板件 / 法兰
// 外轮廓为矩形或圆形，带厚度，可带通孔、圆周孔阵列、边倒角/圆角
struct Plate {
    enum class Shape { RECT, CIRCLE };

    Shape shape = Shape::RECT;

    // 矩形轮廓
    double width = 0.0;
    double height = 0.0;

    // 圆形轮廓（直径）
    double diameter = 0.0;

    // 公共：厚度（拉伸高度）
    double thickness = 0.0;

    std::vector<Hole> holes;                 // 自由孔
    std::vector<BoltCircle> bolt_circles;    // 圆周孔阵列

    double edge_fillet = 0.0;   // 外轮廓边圆角半径（0 = 无）
    double edge_chamfer = 0.0;  // 外轮廓边倒角尺寸（0 = 无）

    nlohmann::json to_json() const;
    static Plate from_json(const nlohmann::json& j);

    // 所有孔（自由孔 + 圆周孔展开），供建模与 DXF 输出复用
    std::vector<Hole> all_holes() const;

    // 校验：尺寸是否合理
    bool valid(std::string* err = nullptr) const;

    // 转换为通用零件（积木清单）
    Part to_part() const;
};

// 排针（PIN header）：塑料座 + 若干贯穿方针
struct PinHeader {
    // 塑料座（原点为左下角，X 为针排列方向，Z 为高度方向）
    double housing_length = 0.0;   // 塑料座长（X）
    double housing_width = 0.0;    // 塑料座宽（Y）
    double housing_height = 0.0;   // 塑料座高（Z）

    // 金属针
    int pin_count = 0;             // 针数
    double pin_pitch = 0.0;        // 针间距
    double pin_section = 0.0;      // 方针截面边长（方 0.64 即 0.64×0.64）
    double pin_top = 0.0;          // 针在塑料座上方伸出长度
    double pin_bottom = 0.0;       // 针在塑料座下方伸出长度

    nlohmann::json to_json() const;
    static PinHeader from_json(const nlohmann::json& j);

    bool valid(std::string* err = nullptr) const;

    // 转换为通用零件（积木清单）
    Part to_part() const;
};

// 基本积木：方块 / 圆柱 / 圆台 / 拉伸体 / 螺旋弹簧 / 旋转体 / 放样 / 扫掠
struct Prim {
    enum class Kind { BOX, CYLINDER, CONE, EXTRUDE, SPRING, REVOLVE, LOFT, SWEEP };

    Kind kind = Kind::BOX;
    // box: d1=长(X), d2=宽(Y), d3=高(Z)
    // cylinder: d1=直径, d2=高(沿 Z)
    // cone: d1=底径, d2=顶径, d3=高(沿 Z)；顶径=0 为圆锥
    // extrude: d1=高(沿 Z)，轮廓由 points 给出
    // spring: d1=线径, d2=中径(圈中心直径), d3=圈数, d4=螺距(沿 Z)
    // revolve: points=[r,z] 半截面，绕 Z 轴旋转；d1=角度(度，默认360)
    // loft: points=截面1(XY), points2=截面2(XY)，d1=两截面高度差
    // sweep: points=截面轮廓(XY)，path=空间路径(3D点序列)
    double d1 = 0.0, d2 = 0.0, d3 = 0.0;
    double d4 = 0.0;
    // 位置：box 为左下角，cylinder/cone 为底面圆心，extrude/revolve/loft 为基准点，spring 为底面中心
    double px = 0.0, py = 0.0, pz = 0.0;

    // extrude/revolve/loft/sweep 的 2D 轮廓（闭合多边形，自动首尾相连）
    std::vector<std::array<double, 2>> points;
    // loft 的截面2
    std::vector<std::array<double, 2>> points2;
    // sweep 的空间路径（3D 点序列）
    std::vector<std::array<double, 3>> path;
};

// 特征操作：加积木 / 减积木（挖孔、开槽）/ 求交
struct Op {
    enum class Kind { ADD, CUT, INTERSECT };

    Kind kind = Kind::ADD;
    Prim prim;

    // 线性阵列（可选）：沿 (array_dx, array_dy, array_dz) 重复 array_count 个
    bool has_array = false;
    int array_count = 0;
    double array_dx = 0.0, array_dy = 0.0, array_dz = 0.0;

    // 圆周阵列（可选）：绕 Z 轴（过 prim 的 px,py）均布 circ_count 个，总角度 circ_total_deg
    bool has_circ_array = false;
    int circ_count = 0;
    double circ_total_deg = 360.0;

    // 镜像（可选）："" | "x"(关于YZ平面) | "y"(关于XZ平面) | "z"(关于XY平面)
    std::string mirror;

    // 体素级细节（可选，让模型更真实）
    double prim_fillet = 0.0;   // 竖直边圆角（box 四角 / cylinder 顶底圆周）
    double prim_chamfer = 0.0;  // 顶边倒角（box 顶面边 / cylinder 顶圆，如针尖）
};

// 通用零件：积木清单（基体 + 特征操作 + 边倒角/圆角 + 抽壳 + 偏移 + 拔模）
struct Part {
    std::vector<Op> ops;   // 第一个 op 必须是 ADD（基体）
    double fillet = 0.0;   // 外轮廓边圆角半径（0 = 无）
    double chamfer = 0.0;  // 外轮廓边倒角尺寸（0 = 无）
    double shell = 0.0;    // 抽壳壁厚（0 = 无，底面开口）
    double offset = 0.0;   // 整体偏移（正=向外膨胀，负=向内收缩，0 = 无）
    double draft = 0.0;    // 拔模角（度，对竖直侧面，0 = 无）

    nlohmann::json to_json() const;
    static Part from_json(const nlohmann::json& j);

    bool valid(std::string* err = nullptr) const;
};

}  // namespace free3d
