# Free3D

二维图纸 → DXF（人工检查）→ STEP 的流水线。用 DeepSeek 视觉模型读图提取参数，中间生成 DXF 供人工纠正，最后用 OpenCascade 出 STEP 实体模型。

## 流水线

```
图像/PDF
  → DeepSeek 视觉识别 → 参数 JSON        (vision)
  → 参数 → DXF 二维图                    (dxf-out)
  → 【人工在 QCAD/AutoCAD 中检查/纠正】
  → DXF → 参数 JSON（读回）              (dxf-in)
  → 参数 → OpenCascade 建模 → STEP       (step)
```

DXF 是「人类可检查的中间层」：AI 读图的不确定性被隔离在这一步，改对了再往下，3D 就不会被带偏。

## 构建

依赖：OpenCascade、nlohmann/json（`brew install opencascade nlohmann-json`），libcurl/CMake 系统自带。

```bash
cmake -S . -B build -DCMAKE_PREFIX_PATH=/opt/homebrew -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

## 使用

```bash
# 1. 图像 → 参数（DeepSeek）
./build/free3d vision --image plate.png --key $DEEPSEEK_API_KEY --out params.json

# 2. 参数 → DXF（人工检查）
./build/free3d dxf-out --params params.json --out plate.dxf

# 3. 【人工用 QCAD/AutoCAD 打开 plate.dxf 检查、修正，另存】

# 4. DXF → 参数（读回）
./build/free3d dxf-in --dxf plate.dxf --out params_fixed.json

# 5. 参数 → STEP
./build/free3d step --params params_fixed.json --out plate.step
```

一键走通（跳过人工环节，用于自动化验证）：

```bash
./build/free3d pipe --image plate.png --key $DEEPSEEK_API_KEY --out plate.step --dxf plate.dxf
```

## 参数 JSON 格式

```json
{
  "shape": "rect",            // "rect" 或 "circle"
  "width": 100.0,             // 矩形宽（rect）
  "height": 50.0,             // 矩形高（rect）
  "diameter": 0.0,            // 圆直径（circle）
  "thickness": 5.0,           // 板厚（拉伸高度）
  "holes": [                  // 自由通孔（中心孔填 x:0,y:0）
    { "x": 25.0, "y": 25.0, "diameter": 10.0 }
  ],
  "bolt_circles": [           // 圆周均布孔阵列（法兰螺栓孔）
    { "pcd": 70.0, "count": 4, "hole_diameter": 8.0, "start_angle": 45.0 }
  ],
  "edge_fillet": 2.0,         // 外轮廓边圆角半径（0 = 无）
  "edge_chamfer": 0.0         // 外轮廓边倒角尺寸（0 = 无，与圆角互斥）
}
```

坐标原点：矩形为左下角，圆形为圆心。单位 mm。

## 当前范围

- 零件类型：矩形/圆形板件 + 通孔 + 圆周孔阵列（法兰）+ 边倒角/圆角 + **排针（PinHeader）**
- DXF 读取：libdxfrw（third_party/，源码集成），支持 LINE / CIRCLE / ARC / LWPOLYLINE / TEXT
- DXF 输出：手写 ASCII（R12，`$ACADVER=AC1009`），厚度标注 `THICKNESS:<值>`，圆角用 ARC
- STEP 输出：外轮廓拉伸 + 布尔减孔 + BRepFillet 边倒角/圆角 + 排针（塑料座+贯穿针 compound）

## 排针参数格式

```json
{
  "type": "pinheader",
  "housing_length": 10.16,   // 塑料座长
  "housing_width": 2.5,      // 塑料座宽
  "housing_height": 2.5,     // 塑料座高（塑高）
  "pin_count": 4,            // 针数
  "pin_pitch": 2.54,         // 针间距
  "pin_section": 0.64,       // 方针截面边长
  "pin_top": 6.0,            // 上方伸出
  "pin_bottom": 3.0          // 下方伸出
}
```

识别排针：`free3d vision --part pinheader --image 图纸.png --key $KEY --out pin.json`

## 通用零件格式（积木清单）

任意零件都可用「积木清单」表达：基体 + 加/减积木 + 阵列 + 倒角。

```json
{
  "type": "part",
  "ops": [
    { "op": "add", "shape": "box", "dim": [10.16, 2.5, 2.5], "pos": [0, 0, 0] },
    { "op": "add", "shape": "box", "dim": [0.64, 0.64, 11.5], "pos": [0.95, 0.93, -3.0], "array": [4, 2.54, 0, 0] }
  ],
  "fillet": 0,
  "chamfer": 0
}
```

- `shape`：`box`（dim=长×宽×高）、`cylinder`（dim=直径×高）、`cone`（dim=底径×顶径×高，顶径 0=圆锥）、`extrude`（points=多边形轮廓 + dim=高）、`revolve`（points=[r,z] 半截面绕 Z 轴旋转）、`loft`（points=截面1 + points2=截面2 + dim=高度差）、`sweep`（points=截面 + path=空间路径）、`spring`（dim=线径×中径×圈数×螺距）
- `op`：`add`（加积木/凸台）、`cut`（挖孔/槽）、`intersect`（求交）
- `pos`：box 为左下角，cylinder/cone 为底面圆心，extrude/revolve/loft 为基准点
- `fillet`/`chamfer`（op 内可选）：该积木的棱边圆角 / 两端倒角
- `shell`（顶级可选）：抽壳壁厚（底面开口）
- `offset`（顶级可选）：整体偏移（正=膨胀，负=收缩）
- `draft`（顶级可选）：拔模角（度，侧面倾斜）
- `array`（可选）：`[数量, x间距, y间距, z间距]` 线性阵列
- `circ_array`（可选）：`[数量, 总角度度]` 圆周阵列（绕 Z 轴过原点）
- `mirror`（可选）：`"x"`/`"y"`/`"z"` 关于 YZ/XZ/XY 平面镜像
- 第一个 op 必须是 `add`（基体）

生成：`free3d step --params part.json --out part.step`

**通用识别**（自动把任意零件图纸分解成积木清单，无需指定类型）：

```bash
free3d vision --part part --image 图纸.png --key $KEY --out part.json
free3d step   --params part.json --out part.step
```

## 示例

```bash
./build/free3d dxf-out --params examples/flange.json --out output/flange.dxf
./build/free3d step    --params examples/flange.json --out output/flange.step
```

后续可扩展：多视图图纸、凸台/沉头孔、自由多边形轮廓（用 libdxfrw 读回的 LWPOLYLINE 直接拉伸）、螺纹、DWG 输入。
