#include "dxf_in.h"

#include <drw_base.h>
#include <drw_entities.h>
#include <drw_interface.h>
#include <libdwgr.h>
#include <libdxfrw.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>
#include <vector>

namespace free3d {

namespace {

// 收集到的几何
struct Collected {
    struct Line { double x1, y1, x2, y2; };
    struct Circ { double cx, cy, r; };
    std::vector<Line> lines;
    std::vector<Circ> circles;
    std::vector<Circ> arcs;
    double thickness = 0.0;
    bool has_thickness = false;
    std::vector<std::string> texts;  // 所有 TEXT 内容（供 dxf_to_part 解析 FREE3D 标注）
};

// 实现 DRW_Interface，只关心 Line/Circle/Arc/LWPolyline/Text，其余空实现
class Collector : public DRW_Interface {
public:
    Collected data;

    void addHeader(const DRW_Header*) override {}
    void addLType(const DRW_LType&) override {}
    void addLayer(const DRW_Layer&) override {}
    void addDimStyle(const DRW_Dimstyle&) override {}
    void addVport(const DRW_Vport&) override {}
    void addTextStyle(const DRW_Textstyle&) override {}
    void addAppId(const DRW_AppId&) override {}
    void addBlock(const DRW_Block&) override {}
    void setBlock(int) override {}
    void endBlock() override {}
    void addPoint(const DRW_Point&) override {}

    void addLine(const DRW_Line& d) override {
        data.lines.push_back({d.basePoint.x, d.basePoint.y, d.secPoint.x, d.secPoint.y});
    }
    void addRay(const DRW_Ray&) override {}
    void addXline(const DRW_Xline&) override {}

    void addCircle(const DRW_Circle& d) override {
        data.circles.push_back({d.basePoint.x, d.basePoint.y, d.radious});
    }
    void addArc(const DRW_Arc& d) override {
        data.arcs.push_back({d.basePoint.x, d.basePoint.y, d.radious});
    }
    void addEllipse(const DRW_Ellipse&) override {}

    void addLWPolyline(const DRW_LWPolyline& d) override {
        bool closed = (d.flags & 1);
        for (size_t i = 0; i + 1 < d.vertlist.size(); i++) {
            const auto& a = d.vertlist[i];
            const auto& b = d.vertlist[i + 1];
            data.lines.push_back({a->x, a->y, b->x, b->y});
        }
        if (closed && d.vertlist.size() >= 2) {
            const auto& a = d.vertlist.back();
            const auto& b = d.vertlist.front();
            data.lines.push_back({a->x, a->y, b->x, b->y});
        }
    }
    void addPolyline(const DRW_Polyline&) override {}
    void addSpline(const DRW_Spline*) override {}
    void addKnot(const DRW_Entity&) override {}
    void addInsert(const DRW_Insert&) override {}
    void addTrace(const DRW_Trace&) override {}
    void add3dFace(const DRW_3Dface&) override {}
    void addSolid(const DRW_Solid&) override {}
    void addMText(const DRW_MText&) override {}

    void addText(const DRW_Text& d) override {
        data.texts.push_back(d.text);
        const std::string prefix = "THICKNESS:";
        if (d.text.rfind(prefix, 0) == 0) {
            try {
                double t = std::stod(d.text.substr(prefix.size()));
                if (t > 0.0) {
                    data.thickness = t;
                    data.has_thickness = true;
                }
            } catch (...) {
            }
        }
    }

    void addDimAlign(const DRW_DimAligned*) override {}
    void addDimLinear(const DRW_DimLinear*) override {}
    void addDimRadial(const DRW_DimRadial*) override {}
    void addDimDiametric(const DRW_DimDiametric*) override {}
    void addDimAngular(const DRW_DimAngular*) override {}
    void addDimAngular3P(const DRW_DimAngular3p*) override {}
    void addDimOrdinate(const DRW_DimOrdinate*) override {}
    void addLeader(const DRW_Leader*) override {}
    void addHatch(const DRW_Hatch*) override {}
    void addViewport(const DRW_Viewport&) override {}
    void addImage(const DRW_Image*) override {}
    void linkImage(const DRW_ImageDef*) override {}
    void addComment(const char*) override {}

    void writeHeader(DRW_Header&) override {}
    void writeBlocks() override {}
    void writeBlockRecords() override {}
    void writeEntities() override {}
    void writeLTypes() override {}
    void writeLayers() override {}
    void writeTextstyles() override {}
    void writeVports() override {}
    void writeDimstyles() override {}
    void writeObjects() override {}
    void writeAppId() override {}
};

}  // namespace

Plate dxf_to_plate(const std::string& dxf) {
    Collector collector;
    std::string content = dxf;  // readAscii 需要非 const 引用
    dxfRW rw("");
    bool ok = rw.readAscii(&collector, true, content);

    Plate p;
    if (!ok) return p;  // 读取失败，返回空 Plate

    p.thickness = collector.data.has_thickness ? collector.data.thickness : 0.0;

    const auto& lines = collector.data.lines;
    const auto& circles = collector.data.circles;
    const auto& arcs = collector.data.arcs;

    if (!lines.empty()) {
        // 矩形板：LINE 包围盒作为外轮廓
        double min_x = 1e18, min_y = 1e18, max_x = -1e18, max_y = -1e18;
        for (const auto& l : lines) {
            min_x = std::min({min_x, l.x1, l.x2});
            min_y = std::min({min_y, l.y1, l.y2});
            max_x = std::max({max_x, l.x1, l.x2});
            max_y = std::max({max_y, l.y1, l.y2});
        }
        p.shape = Plate::Shape::RECT;
        p.width = max_x - min_x;
        p.height = max_y - min_y;
        if (!arcs.empty()) {
            double r = 0.0;
            for (const auto& a : arcs) r = std::max(r, a.r);
            p.edge_fillet = r;
        }
        for (const auto& c : circles) {
            p.holes.push_back({c.cx - min_x, c.cy - min_y, c.r * 2.0});
        }
    } else if (!circles.empty()) {
        // 圆形板：最大圆为外轮廓，其余为孔
        auto largest = std::max_element(circles.begin(), circles.end(),
                                        [](const Collected::Circ& a, const Collected::Circ& b) {
                                            return a.r < b.r;
                                        });
        p.shape = Plate::Shape::CIRCLE;
        p.diameter = largest->r * 2.0;
        for (const auto& c : circles) {
            if (&c == &(*largest)) continue;
            p.holes.push_back({c.cx - largest->cx, c.cy - largest->cy, c.r * 2.0});
        }
    }

    return p;
}

// Collector → 文本描述
std::string geometry_to_text(const Collector& collector) {
    std::ostringstream os;
    os << "二维图纸的几何实体（单位 mm）：\n";
    for (const auto& l : collector.data.lines) {
        os << "LINE (" << l.x1 << "," << l.y1 << ")-(" << l.x2 << "," << l.y2 << ")\n";
    }
    for (const auto& c : collector.data.circles) {
        os << "CIRCLE 圆心(" << c.cx << "," << c.cy << ") 半径" << c.r << "\n";
    }
    for (const auto& a : collector.data.arcs) {
        os << "ARC 圆心(" << a.cx << "," << a.cy << ") 半径" << a.r << "\n";
    }
    for (const auto& t : collector.data.texts) {
        os << "TEXT \"" << t << "\"\n";
    }
    return os.str();
}

std::string dxf_to_geometry_text(const std::string& dxf) {
    Collector collector;
    std::string content = dxf;
    dxfRW rw("");
    bool ok = rw.readAscii(&collector, true, content);
    if (!ok) return "";
    return geometry_to_text(collector);
}

std::string file_to_geometry_text(const std::string& path) {
    Collector collector;
    std::string ext = path;
    auto dot = ext.find_last_of('.');
    if (dot != std::string::npos) ext = ext.substr(dot + 1);
    for (auto& c : ext) c = static_cast<char>(std::tolower(c));
    bool ok;
    if (ext == "dwg") {
        dwgR rw(path.c_str());
        ok = rw.read(&collector, true);
    } else {
        dxfRW rw(path.c_str());
        ok = rw.read(&collector, true);
    }
    if (!ok) return "";
    return geometry_to_text(collector);
}

Part dxf_to_part(const std::string& dxf) {
    Collector collector;
    std::string content = dxf;
    dxfRW rw("");
    bool ok = rw.readAscii(&collector, true, content);

    Part part;
    if (!ok) return part;

    int cur_idx = -1;  // 当前 op 索引（用于关联 PTS/PTS2/PATH）

    for (const auto& text : collector.data.texts) {
        if (text.rfind("FREE3D ", 0) != 0) continue;
        std::istringstream ss(text);
        std::string tok;
        ss >> tok;  // FREE3D
        ss >> tok;  // 类型

        if (tok == "ADD" || tok == "CUT" || tok == "INT") {
            Op op;
            op.kind = (tok == "ADD") ? Op::Kind::ADD
                      : (tok == "CUT") ? Op::Kind::CUT : Op::Kind::INTERSECT;
            ss >> tok;  // shape
            if (tok == "BOX") op.prim.kind = Prim::Kind::BOX;
            else if (tok == "CYL") op.prim.kind = Prim::Kind::CYLINDER;
            else if (tok == "CONE") op.prim.kind = Prim::Kind::CONE;
            else if (tok == "EXT") op.prim.kind = Prim::Kind::EXTRUDE;
            else if (tok == "REV") op.prim.kind = Prim::Kind::REVOLVE;
            else if (tok == "LOFT") op.prim.kind = Prim::Kind::LOFT;
            else if (tok == "SWP") op.prim.kind = Prim::Kind::SWEEP;
            else if (tok == "SPR") op.prim.kind = Prim::Kind::SPRING;
            ss >> op.prim.d1 >> op.prim.d2 >> op.prim.d3;
            if (op.prim.kind == Prim::Kind::SPRING) ss >> op.prim.d4;
            ss >> tok;  // "@px"
            if (!tok.empty() && tok[0] == '@') op.prim.px = std::stod(tok.substr(1));
            ss >> op.prim.py >> op.prim.pz;
            while (ss >> tok) {
                if (tok == "FILT") ss >> op.prim_fillet;
                else if (tok == "CHAM") ss >> op.prim_chamfer;
                else if (tok == "ARR") {
                    op.has_array = true;
                    ss >> op.array_count >> op.array_dx >> op.array_dy >> op.array_dz;
                } else if (tok == "CIRC") {
                    op.has_circ_array = true;
                    ss >> op.circ_count >> op.circ_total_deg;
                } else if (tok == "MIR") ss >> op.mirror;
            }
            part.ops.push_back(op);
            cur_idx = static_cast<int>(part.ops.size()) - 1;
        } else if (tok == "PTS" || tok == "PTS2" || tok == "PATH") {
            if (cur_idx < 0 || cur_idx >= static_cast<int>(part.ops.size())) continue;
            Op& op = part.ops[cur_idx];
            std::string pt;
            while (ss >> pt) {
                size_t c1 = pt.find(',');
                if (c1 == std::string::npos) continue;
                double x = std::stod(pt.substr(0, c1));
                if (tok == "PATH") {
                    size_t c2 = pt.find(',', c1 + 1);
                    if (c2 == std::string::npos) continue;
                    double y = std::stod(pt.substr(c1 + 1, c2 - c1 - 1));
                    double z = std::stod(pt.substr(c2 + 1));
                    op.prim.path.push_back({x, y, z});
                } else {
                    double y = std::stod(pt.substr(c1 + 1));
                    if (tok == "PTS") op.prim.points.push_back({x, y});
                    else op.prim.points2.push_back({x, y});
                }
            }
        } else if (tok == "TOP") {
            std::string k;
            while (ss >> k) {
                if (k == "FILT") ss >> part.fillet;
                else if (k == "CHAM") ss >> part.chamfer;
                else if (k == "SHELL") ss >> part.shell;
                else if (k == "OFF") ss >> part.offset;
                else if (k == "DRAFT") ss >> part.draft;
            }
        }
    }

    return part;
}

}  // namespace free3d
