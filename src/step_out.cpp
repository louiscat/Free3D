#include "step_out.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRep_Builder.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepFilletAPI_MakeChamfer.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepOffsetAPI_DraftAngle.hxx>
#include <BRepOffsetAPI_MakeOffsetShape.hxx>
#include <BRepOffsetAPI_MakePipe.hxx>
#include <BRepOffsetAPI_MakeThickSolid.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCone.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <GeomAbs_CurveType.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <Poly_Triangulation.hxx>
#include <STEPControl_Reader.hxx>
#include <STEPControl_Writer.hxx>
#include <Standard_Failure.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>
#include <BRep_Tool.hxx>
#include <gp_Ax1.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <gp_Dir.hxx>
#include <gp_Pln.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>

namespace free3d {

namespace {

// 遍历形状的所有唯一边（去重）
std::vector<TopoDS_Edge> collect_edges(const TopoDS_Shape& shape) {
    TopTools_IndexedMapOfShape edge_map;
    TopExp::MapShapes(shape, TopAbs_EDGE, edge_map);
    std::vector<TopoDS_Edge> edges;
    for (int i = 1; i <= edge_map.Extent(); i++) {
        edges.push_back(TopoDS::Edge(edge_map(i)));
    }
    return edges;
}

// 竖直直线边（矩形板的四角边，长度 ≈ 厚度）
bool is_vertical_edge(const TopoDS_Edge& e, double thickness) {
    TopoDS_Vertex v1 = TopExp::FirstVertex(e);
    TopoDS_Vertex v2 = TopExp::LastVertex(e);
    if (v1.IsNull() || v2.IsNull()) return false;
    gp_Pnt p1 = BRep_Tool::Pnt(v1);
    gp_Pnt p2 = BRep_Tool::Pnt(v2);
    bool vertical = std::abs(p1.X() - p2.X()) < 1e-7 && std::abs(p1.Y() - p2.Y()) < 1e-7;
    double zlen = std::abs(p1.Z() - p2.Z());
    return vertical && zlen > thickness * 0.5;
}

// 顶面水平边（box 顶面 4 条边，用于针尖倒角）
bool is_top_edge(const TopoDS_Edge& e, double top_z) {
    TopoDS_Vertex v1 = TopExp::FirstVertex(e);
    TopoDS_Vertex v2 = TopExp::LastVertex(e);
    if (v1.IsNull() || v2.IsNull()) return false;
    gp_Pnt p1 = BRep_Tool::Pnt(v1);
    gp_Pnt p2 = BRep_Tool::Pnt(v2);
    return std::abs(p1.Z() - top_z) < 1e-7 && std::abs(p2.Z() - top_z) < 1e-7;
}

// 对单个体素做圆角/倒角（竖直边圆角 或 顶边倒角）
TopoDS_Shape apply_prim_treatment(const TopoDS_Shape& base, const Prim& p,
                                  double fillet, double chamfer, std::string* err) {
    if (fillet <= 0.0 && chamfer <= 0.0) return base;
    bool is_cylinder = (p.kind == Prim::Kind::CYLINDER);
    TopoDS_Shape shape = base;

    // 圆角（竖直边 / 圆边）
    if (fillet > 0.0) {
        std::vector<TopoDS_Edge> targets;
        for (const auto& e : collect_edges(shape)) {
            BRepAdaptor_Curve c(e);
            if (is_cylinder) {
                if (c.GetType() == GeomAbs_Circle) targets.push_back(e);
            } else {
                if (is_vertical_edge(e, p.d3)) targets.push_back(e);
            }
        }
        if (!targets.empty()) {
            try {
                BRepFilletAPI_MakeFillet mk(shape);
                for (const auto& e : targets) mk.Add(fillet, e);
                mk.Build();
                if (mk.IsDone()) shape = mk.Shape();
                else if (err) *err = "prim fillet failed";
            } catch (Standard_Failure& f) {
                if (err) *err = f.GetMessageString() ? f.GetMessageString() : "prim fillet exception";
            }
        }
    }

    // 倒角（顶边 + 底边，如针的两端）
    if (chamfer > 0.0) {
        std::vector<TopoDS_Edge> targets;
        double top_z = is_cylinder ? (p.pz + p.d2) : (p.pz + p.d3);
        double bottom_z = p.pz;
        for (const auto& e : collect_edges(shape)) {
            BRepAdaptor_Curve c(e);
            if (is_cylinder) {
                if (c.GetType() == GeomAbs_Circle) {
                    TopoDS_Vertex v1 = TopExp::FirstVertex(e);
                    gp_Pnt pt = BRep_Tool::Pnt(v1);
                    if (std::abs(pt.Z() - top_z) < 1e-6 ||
                        std::abs(pt.Z() - bottom_z) < 1e-6)
                        targets.push_back(e);
                }
            } else {
                if (is_top_edge(e, top_z) || is_top_edge(e, bottom_z))
                    targets.push_back(e);
            }
        }
        if (!targets.empty()) {
            try {
                BRepFilletAPI_MakeChamfer mk(shape);
                for (const auto& e : targets) mk.Add(chamfer, e);
                mk.Build();
                if (mk.IsDone()) shape = mk.Shape();
                else if (err) *err = "prim chamfer failed";
            } catch (Standard_Failure& f) {
                if (err) *err = f.GetMessageString() ? f.GetMessageString() : "prim chamfer exception";
            }
        }
    }

    return shape;
}

// 对外轮廓边做圆角或倒角
TopoDS_Shape apply_edge_treatment(const TopoDS_Shape& base, const Plate& p,
                                  std::string* err) {
    if (p.edge_fillet <= 0.0 && p.edge_chamfer <= 0.0) return base;

    bool is_circle = (p.shape == Plate::Shape::CIRCLE);
    double zref = p.thickness;

    // 收集目标边
    std::vector<TopoDS_Edge> targets;
    for (const auto& e : collect_edges(base)) {
        BRepAdaptor_Curve c(e);
        if (is_circle) {
            // 只选外轮廓的圆边（半径 ≈ diameter/2），排除孔边
            if (c.GetType() == GeomAbs_Circle) {
                gp_Circ circ = c.Circle();
                if (std::abs(circ.Radius() - p.diameter / 2.0) < 1e-6)
                    targets.push_back(e);
            }
        } else {
            if (is_vertical_edge(e, zref)) targets.push_back(e);
        }
    }

    if (targets.empty()) {
        if (err) *err = "no edge matched for fillet/chamfer";
        return base;
    }

    try {
        if (p.edge_fillet > 0.0) {
            BRepFilletAPI_MakeFillet mk(base);
            for (const auto& e : targets) mk.Add(p.edge_fillet, e);
            mk.Build();
            if (!mk.IsDone()) {
                if (err) *err = "fillet failed";
                return base;
            }
            return mk.Shape();
        }
        BRepFilletAPI_MakeChamfer mk(base);
        for (const auto& e : targets) mk.Add(p.edge_chamfer, e);
        mk.Build();
        if (!mk.IsDone()) {
            if (err) *err = "chamfer failed";
            return base;
        }
        return mk.Shape();
    } catch (Standard_Failure& f) {
        if (err) *err = f.GetMessageString() ? f.GetMessageString() : "edge treatment exception";
        return base;
    }
}

// 体素 → OCCT 形状
TopoDS_Shape make_prim(const Prim& p) {
    gp_Ax2 ax(gp_Pnt(p.px, p.py, p.pz), gp_Dir(0.0, 0.0, 1.0));
    switch (p.kind) {
        case Prim::Kind::BOX:
            return BRepPrimAPI_MakeBox(gp_Pnt(p.px, p.py, p.pz), p.d1, p.d2, p.d3).Shape();
        case Prim::Kind::CYLINDER:
            return BRepPrimAPI_MakeCylinder(ax, p.d1 / 2.0, p.d2).Shape();
        case Prim::Kind::CONE:
            return BRepPrimAPI_MakeCone(ax, p.d1 / 2.0, p.d2 / 2.0, p.d3).Shape();
        case Prim::Kind::EXTRUDE: {
            if (p.points.size() < 3) return TopoDS_Shape();
            BRepBuilderAPI_MakePolygon poly;
            for (const auto& pt : p.points) {
                poly.Add(gp_Pnt(p.px + pt[0], p.py + pt[1], p.pz));
            }
            poly.Close();
            TopoDS_Wire wire = poly.Wire();
            TopoDS_Face face = BRepBuilderAPI_MakeFace(wire).Face();
            return BRepPrimAPI_MakePrism(face, gp_Vec(0.0, 0.0, p.d1)).Shape();
        }
        case Prim::Kind::SPRING: {
            const double kPi = 3.14159265358979323846;
            double wire_r = p.d1 / 2.0;
            double mean_r = p.d2 / 2.0;
            double turns = std::max(0.1, p.d3);
            double pitch = p.d4;
            const int seg_per_turn = 48;
            int total = std::max(2, static_cast<int>(std::ceil(turns * seg_per_turn)));

            // 螺旋线（折线近似）
            BRepBuilderAPI_MakePolygon poly;
            for (int i = 0; i <= total; i++) {
                double t = static_cast<double>(i) / seg_per_turn;
                double ang = t * 2.0 * kPi;
                double z = t * pitch;
                poly.Add(gp_Pnt(p.px + mean_r * std::cos(ang),
                                p.py + mean_r * std::sin(ang),
                                p.pz + z));
            }
            TopoDS_Wire path = poly.Wire();

            // 圆截面（起点处，法线沿螺旋线切线方向）
            gp_Pnt start_pt(p.px + mean_r, p.py, p.pz);
            gp_Dir tangent(0.0, mean_r, pitch / (2.0 * kPi));
            gp_Ax2 circ_ax(start_pt, tangent);
            TopoDS_Edge circ_edge = BRepBuilderAPI_MakeEdge(gp_Circ(circ_ax, wire_r)).Edge();
            TopoDS_Wire profile = BRepBuilderAPI_MakeWire(circ_edge).Wire();

            // 扫掠
            BRepOffsetAPI_MakePipe pipe(path, profile);
            return pipe.Shape();
        }
        case Prim::Kind::REVOLVE: {
            if (p.points.size() < 3) return TopoDS_Shape();
            // points = [r, z] 半截面，在 XZ 平面，绕 Z 轴旋转
            BRepBuilderAPI_MakePolygon poly;
            for (const auto& pt : p.points) {
                poly.Add(gp_Pnt(p.px + pt[0], p.py, p.pz + pt[1]));
            }
            poly.Close();
            TopoDS_Wire wire = poly.Wire();
            TopoDS_Face face = BRepBuilderAPI_MakeFace(wire).Face();
            gp_Ax1 axis(gp_Pnt(p.px, p.py, p.pz), gp_Dir(0.0, 0.0, 1.0));
            const double kPi = 3.14159265358979323846;
            double angle_deg = (p.d1 > 0.0 ? p.d1 : 360.0);
            double angle = angle_deg * kPi / 180.0;
            return BRepPrimAPI_MakeRevol(face, axis, angle).Shape();
        }
        case Prim::Kind::LOFT: {
            if (p.points.size() < 3 || p.points2.size() < 3) return TopoDS_Shape();
            BRepBuilderAPI_MakePolygon poly1;
            for (const auto& pt : p.points) {
                poly1.Add(gp_Pnt(p.px + pt[0], p.py + pt[1], p.pz));
            }
            poly1.Close();
            BRepBuilderAPI_MakePolygon poly2;
            for (const auto& pt : p.points2) {
                poly2.Add(gp_Pnt(p.px + pt[0], p.py + pt[1], p.pz + p.d1));
            }
            poly2.Close();

            BRepOffsetAPI_ThruSections loft(true, false);
            loft.AddWire(poly1.Wire());
            loft.AddWire(poly2.Wire());
            loft.Build();
            return loft.Shape();
        }
        case Prim::Kind::SWEEP: {
            if (p.points.size() < 3 || p.path.size() < 2) return TopoDS_Shape();
            // 截面：路径起点的 XY 平面，points 是相对起点的 2D 偏移
            gp_Pnt start(p.path[0][0], p.path[0][1], p.path[0][2]);
            BRepBuilderAPI_MakePolygon poly;
            for (const auto& pt : p.points) {
                poly.Add(gp_Pnt(start.X() + pt[0], start.Y() + pt[1], start.Z()));
            }
            poly.Close();
            TopoDS_Wire profile = poly.Wire();
            // 路径
            BRepBuilderAPI_MakePolygon path;
            for (const auto& pt : p.path) {
                path.Add(gp_Pnt(pt[0], pt[1], pt[2]));
            }
            TopoDS_Wire path_wire = path.Wire();
            BRepOffsetAPI_MakePipe pipe(path_wire, profile);
            return pipe.Shape();
        }
    }
    return TopoDS_Shape();
}

// 找 z 坐标最低的面（作为抽壳开口面）
TopoDS_Face find_bottom_face(const TopoDS_Shape& shape) {
    double min_z = 1e18;
    TopoDS_Face bottom;
    for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next()) {
        TopoDS_Face face = TopoDS::Face(ex.Current());
        for (TopExp_Explorer vx(face, TopAbs_VERTEX); vx.More(); vx.Next()) {
            gp_Pnt pt = BRep_Tool::Pnt(TopoDS::Vertex(vx.Current()));
            if (pt.Z() < min_z) {
                min_z = pt.Z();
                bottom = face;
            }
        }
    }
    return bottom;
}

// 抽壳（底面开口）
TopoDS_Shape apply_shell(const TopoDS_Shape& shape, double thickness, std::string* err) {
    TopoDS_Face bottom = find_bottom_face(shape);
    if (bottom.IsNull()) {
        if (err) *err = "no bottom face for shell";
        return shape;
    }
    TopTools_ListOfShape faces;
    faces.Append(bottom);
    try {
        BRepOffsetAPI_MakeThickSolid mk;
        mk.MakeThickSolidByJoin(shape, faces, thickness, 1e-6);
        if (!mk.IsDone()) {
            if (err) *err = "shell failed";
            return shape;
        }
        return mk.Shape();
    } catch (Standard_Failure& f) {
        if (err) *err = f.GetMessageString() ? f.GetMessageString() : "shell exception";
        return shape;
    }
}

// 整体偏移（正=膨胀，负=收缩）
TopoDS_Shape apply_offset(const TopoDS_Shape& shape, double offset, std::string* err) {
    try {
        BRepOffsetAPI_MakeOffsetShape mk;
        mk.PerformBySimple(shape, offset);
        if (!mk.IsDone()) {
            if (err) *err = "offset failed";
            return shape;
        }
        return mk.Shape();
    } catch (Standard_Failure& f) {
        if (err) *err = f.GetMessageString() ? f.GetMessageString() : "offset exception";
        return shape;
    }
}

// 拔模（对竖直侧面，中性面为底面 z=0，方向沿 +Z）
TopoDS_Shape apply_draft(const TopoDS_Shape& shape, double angle_deg, std::string* err) {
    const double kPi = 3.14159265358979323846;
    double angle = angle_deg * kPi / 180.0;
    try {
        BRepOffsetAPI_DraftAngle mk(shape);
        gp_Dir dir(0.0, 0.0, 1.0);
        gp_Pln neutral(gp_Pnt(0.0, 0.0, 0.0), gp_Dir(0.0, 0.0, 1.0));
        int count = 0;
        for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next()) {
            TopoDS_Face face = TopoDS::Face(ex.Current());
            BRepAdaptor_Surface surf(face);
            if (surf.GetType() == GeomAbs_Plane) {
                gp_Pln pln = surf.Plane();
                gp_Dir normal = pln.Axis().Direction();
                if (std::abs(normal.Z()) < 0.1) {  // 竖直面（法线水平）
                    mk.Add(face, dir, angle, neutral);
                    count++;
                }
            }
        }
        if (count == 0) {
            if (err) *err = "no vertical face for draft";
            return shape;
        }
        mk.Build();
        if (!mk.IsDone()) {
            if (err) *err = "draft failed";
            return shape;
        }
        return mk.Shape();
    } catch (Standard_Failure& f) {
        if (err) *err = f.GetMessageString() ? f.GetMessageString() : "draft exception";
        return shape;
    }
}

}  // namespace

bool plate_to_step(const Plate& p, const std::string& path, std::string* err) {
    auto fail = [&](const std::string& m) {
        if (err) *err = m;
        return false;
    };

    if (!p.valid(err)) return false;

    try {
        TopoDS_Shape plate;

        // 外轮廓实体：矩形板 / 圆板（拉伸体）
        if (p.shape == Plate::Shape::CIRCLE) {
            gp_Ax2 ax(gp_Pnt(0.0, 0.0, 0.0), gp_Dir(0.0, 0.0, 1.0));
            plate = BRepPrimAPI_MakeCylinder(ax, p.diameter / 2.0, p.thickness).Shape();
        } else {
            plate = BRepPrimAPI_MakeBox(p.width, p.height, p.thickness).Shape();
        }

        // 布尔减掉所有通孔（自由孔 + 圆周孔展开）
        for (const auto& h : p.all_holes()) {
            gp_Ax2 ax(gp_Pnt(h.x, h.y, -1.0), gp_Dir(0.0, 0.0, 1.0));
            TopoDS_Shape cyl =
                BRepPrimAPI_MakeCylinder(ax, h.diameter / 2.0, p.thickness + 2.0).Shape();
            plate = BRepAlgoAPI_Cut(plate, cyl).Shape();
        }

        // 外轮廓边倒角/圆角（在减孔之后，只处理外轮廓边）
        std::string treat_err;
        plate = apply_edge_treatment(plate, p, &treat_err);

        STEPControl_Writer writer;
        if (writer.Transfer(plate, STEPControl_AsIs) != IFSelect_RetDone) {
            return fail("OCCT: Transfer to STEP model failed");
        }
        if (writer.Write(path.c_str()) != IFSelect_RetDone) {
            return fail("OCCT: writing STEP file failed: " + path);
        }
        return true;
    } catch (Standard_Failure& f) {
        std::string msg = "OCCT exception: ";
        if (f.GetMessageString()) msg += f.GetMessageString();
        return fail(msg);
    }
}

bool pinheader_to_step(const PinHeader& p, const std::string& path, std::string* err) {
    auto fail = [&](const std::string& m) {
        if (err) *err = m;
        return false;
    };
    if (!p.valid(err)) return false;

    try {
        TopoDS_Compound comp;
        BRep_Builder builder;
        builder.MakeCompound(comp);

        // 塑料座（原点 0,0,0）
        TopoDS_Shape housing =
            BRepPrimAPI_MakeBox(p.housing_length, p.housing_width, p.housing_height).Shape();
        builder.Add(comp, housing);

        // 贯穿方针（上下伸出）
        double pin_len = p.pin_bottom + p.housing_height + p.pin_top;
        double y_off = (p.housing_width - p.pin_section) / 2.0;
        for (int i = 0; i < p.pin_count; i++) {
            // 针中心在 pin_pitch*(i+0.5)，起点减去半个截面
            double cx = p.pin_pitch * (i + 0.5);
            double x = cx - p.pin_section / 2.0;
            TopoDS_Shape pin = BRepPrimAPI_MakeBox(
                gp_Pnt(x, y_off, -p.pin_bottom),
                p.pin_section, p.pin_section, pin_len).Shape();
            builder.Add(comp, pin);
        }

        STEPControl_Writer writer;
        if (writer.Transfer(comp, STEPControl_AsIs) != IFSelect_RetDone)
            return fail("OCCT: Transfer pinheader to STEP failed");
        if (writer.Write(path.c_str()) != IFSelect_RetDone)
            return fail("OCCT: writing STEP file failed: " + path);
        return true;
    } catch (Standard_Failure& f) {
        std::string msg = "OCCT exception: ";
        if (f.GetMessageString()) msg += f.GetMessageString();
        return fail(msg);
    }
}

bool part_to_step(const Part& part, const std::string& path, std::string* err) {
    auto fail = [&](const std::string& m) {
        if (err) *err = m;
        return false;
    };
    if (!part.valid(err)) return false;

    try {
        TopoDS_Shape shape;
        bool first = true;

        // 依次执行特征树：第一个 ADD 为基体，后续 add/cut/intersect 依次布尔运算
        const double kPi = 3.14159265358979323846;
        for (const auto& op : part.ops) {
            int lin_count = op.has_array ? std::max(1, op.array_count) : 1;
            int circ_count = op.has_circ_array ? std::max(1, op.circ_count) : 1;
            for (int li = 0; li < lin_count; li++) {
                for (int ci = 0; ci < circ_count; ci++) {
                    Prim p = op.prim;
                    p.px += li * op.array_dx;
                    p.py += li * op.array_dy;
                    p.pz += li * op.array_dz;

                    TopoDS_Shape prim_shape = make_prim(p);

                    // 圆周阵列旋转（绕 Z 轴过原点）
                    if (op.has_circ_array && ci > 0) {
                        double angle = ci * op.circ_total_deg / circ_count * kPi / 180.0;
                        gp_Trsf trsf;
                        trsf.SetRotation(
                            gp_Ax1(gp_Pnt(0.0, 0.0, 0.0), gp_Dir(0.0, 0.0, 1.0)), angle);
                        prim_shape = BRepBuilderAPI_Transform(prim_shape, trsf).Shape();
                    }

                    // 镜像
                    if (!op.mirror.empty()) {
                        gp_Trsf trsf;
                        if (op.mirror == "x")
                            trsf.SetMirror(gp_Ax2(gp_Pnt(0.0, 0.0, 0.0), gp_Dir(1.0, 0.0, 0.0)));
                        else if (op.mirror == "y")
                            trsf.SetMirror(gp_Ax2(gp_Pnt(0.0, 0.0, 0.0), gp_Dir(0.0, 1.0, 0.0)));
                        else if (op.mirror == "z")
                            trsf.SetMirror(gp_Ax2(gp_Pnt(0.0, 0.0, 0.0), gp_Dir(0.0, 0.0, 1.0)));
                        prim_shape = BRepBuilderAPI_Transform(prim_shape, trsf).Shape();
                    }

                    // 体素级细节：竖直边圆角 / 顶边倒角
                    if (op.prim_fillet > 0.0 || op.prim_chamfer > 0.0) {
                        prim_shape = apply_prim_treatment(
                            prim_shape, p, op.prim_fillet, op.prim_chamfer, err);
                    }

                    if (first) {
                        // 基体：应用顶级圆角/倒角（只作用于基体本身，不影响后续积木）
                        if (part.fillet > 0.0 || part.chamfer > 0.0) {
                            prim_shape = apply_prim_treatment(
                                prim_shape, p, part.fillet, part.chamfer, err);
                        }
                        shape = prim_shape;
                        first = false;
                    } else if (op.kind == Op::Kind::ADD) {
                        TopoDS_Shape fused = BRepAlgoAPI_Fuse(shape, prim_shape).Shape();
                        int fc = 0;
                        for (TopExp_Explorer ex(fused, TopAbs_FACE); ex.More(); ex.Next()) fc++;
                        if (fc > 0) shape = fused;
                        // 共面接触可能导致 Fuse 返回空，此时保留原 shape（跳过该积木）
                    } else if (op.kind == Op::Kind::CUT) {
                        shape = BRepAlgoAPI_Cut(shape, prim_shape).Shape();
                    } else {  // INTERSECT
                        BRepAlgoAPI_Common common(shape, prim_shape);
                        common.Build();
                        if (!common.IsDone()) {
                            if (err) *err = "intersect failed";
                            return false;
                        }
                        shape = common.Shape();
                    }
                }
            }
        }

        // 抽壳（底面开口）
        if (part.shell > 0.0) {
            shape = apply_shell(shape, part.shell, err);
        }
        // 整体偏移
        if (part.offset != 0.0) {
            shape = apply_offset(shape, part.offset, err);
        }
        // 拔模
        if (part.draft > 0.0) {
            shape = apply_draft(shape, part.draft, err);
        }

        STEPControl_Writer writer;
        if (writer.Transfer(shape, STEPControl_AsIs) != IFSelect_RetDone)
            return fail("OCCT: Transfer part to STEP failed");
        if (writer.Write(path.c_str()) != IFSelect_RetDone)
            return fail("OCCT: writing STEP file failed: " + path);
        return true;
    } catch (Standard_Failure& f) {
        std::string msg = "OCCT exception: ";
        if (f.GetMessageString()) msg += f.GetMessageString();
        return fail(msg);
    }
}

bool step_to_obj(const std::string& step_path, const std::string& obj_path,
                 std::string* err) {
    auto fail = [&](const std::string& m) {
        if (err) *err = m;
        return false;
    };

    try {
        STEPControl_Reader reader;
        if (reader.ReadFile(step_path.c_str()) != IFSelect_RetDone)
            return fail("cannot read STEP: " + step_path);
        reader.TransferRoots();
        TopoDS_Shape shape = reader.OneShape();

        // 三角化（线性偏差 0.5mm）
        BRepMesh_IncrementalMesh mesh(shape, 0.5);

        std::vector<gp_Pnt> verts;
        std::vector<std::array<int, 3>> tris;
        int offset = 0;
        for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next()) {
            TopoDS_Face face = TopoDS::Face(ex.Current());
            TopLoc_Location loc;
            Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, loc);
            if (tri.IsNull()) continue;
            for (int i = 1; i <= tri->NbNodes(); i++)
                verts.push_back(tri->Node(i).Transformed(loc.Transformation()));
            for (int i = 1; i <= tri->NbTriangles(); i++) {
                int a, b, c;
                tri->Triangle(i).Get(a, b, c);
                tris.push_back({offset + a - 1, offset + b - 1, offset + c - 1});
            }
            offset = static_cast<int>(verts.size());
        }

        if (verts.empty()) return fail("no triangulation produced");

        std::ofstream out(obj_path);
        if (!out) return fail("cannot write OBJ: " + obj_path);
        out << std::fixed << std::setprecision(6);
        for (const auto& v : verts)
            out << "v " << v.X() << " " << v.Y() << " " << v.Z() << "\n";
        for (const auto& t : tris)
            out << "f " << t[0] + 1 << " " << t[1] + 1 << " " << t[2] + 1 << "\n";
        return true;
    } catch (Standard_Failure& f) {
        std::string msg = "OCCT exception: ";
        if (f.GetMessageString()) msg += f.GetMessageString();
        return fail(msg);
    }
}

}  // namespace free3d
