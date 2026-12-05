#include "dxf_out.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace free3d {

namespace {

void gc(std::ostringstream& os, int code, const std::string& value) {
    os << code << "\n" << value << "\n";
}

std::string fmt(double v) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(6) << v;
    return os.str();
}

void line(std::ostringstream& os, const std::string& layer,
          double x1, double y1, double x2, double y2) {
    gc(os, 0, "LINE");
    gc(os, 8, layer);
    gc(os, 10, fmt(x1)); gc(os, 20, fmt(y1)); gc(os, 30, "0");
    gc(os, 11, fmt(x2)); gc(os, 21, fmt(y2)); gc(os, 31, "0");
}

void circle(std::ostringstream& os, const std::string& layer,
            double cx, double cy, double r) {
    gc(os, 0, "CIRCLE");
    gc(os, 8, layer);
    gc(os, 10, fmt(cx)); gc(os, 20, fmt(cy)); gc(os, 30, "0");
    gc(os, 40, fmt(r));
}

void arc(std::ostringstream& os, const std::string& layer,
         double cx, double cy, double r, double a1, double a2) {
    gc(os, 0, "ARC");
    gc(os, 8, layer);
    gc(os, 10, fmt(cx)); gc(os, 20, fmt(cy)); gc(os, 30, "0");
    gc(os, 40, fmt(r));
    gc(os, 50, fmt(a1));
    gc(os, 51, fmt(a2));
}

void text(std::ostringstream& os, const std::string& layer,
          double x, double y, double h, const std::string& s) {
    gc(os, 0, "TEXT");
    gc(os, 8, layer);
    gc(os, 10, fmt(x)); gc(os, 20, fmt(y)); gc(os, 30, "0");
    gc(os, 40, fmt(h));
    gc(os, 1, s);
}

// 矩形外轮廓：支持直角 / 圆角 / 倒角
void rect_outline(std::ostringstream& os, const Plate& p) {
    const double w = p.width, h = p.height;
    if (p.edge_fillet > 0.0) {
        const double r = p.edge_fillet;
        line(os, "OUTLINE", r, 0, w - r, 0);
        line(os, "OUTLINE", w, r, w, h - r);
        line(os, "OUTLINE", w - r, h, r, h);
        line(os, "OUTLINE", 0, h - r, 0, r);
        arc(os, "OUTLINE", r, r, r, 180, 270);       // 左下
        arc(os, "OUTLINE", w - r, r, r, 270, 360);   // 右下
        arc(os, "OUTLINE", w - r, h - r, r, 0, 90);  // 右上
        arc(os, "OUTLINE", r, h - r, r, 90, 180);    // 左上
    } else if (p.edge_chamfer > 0.0) {
        const double c = p.edge_chamfer;
        line(os, "OUTLINE", c, 0, w - c, 0);
        line(os, "OUTLINE", w, c, w, h - c);
        line(os, "OUTLINE", w - c, h, c, h);
        line(os, "OUTLINE", 0, h - c, 0, c);
        line(os, "OUTLINE", c, 0, 0, c);             // 左下斜线
        line(os, "OUTLINE", w - c, 0, w, c);         // 右下斜线
        line(os, "OUTLINE", w - c, h, w, h - c);     // 右上斜线
        line(os, "OUTLINE", c, h, 0, h - c);         // 左上斜线
    } else {
        line(os, "OUTLINE", 0, 0, w, 0);
        line(os, "OUTLINE", w, 0, w, h);
        line(os, "OUTLINE", w, h, 0, h);
        line(os, "OUTLINE", 0, h, 0, 0);
    }
}

}  // namespace

std::string plate_to_dxf(const Plate& p) {
    std::ostringstream os;
    os << "999\nFree3D generated DXF\n";

    gc(os, 0, "SECTION");
    gc(os, 2, "HEADER");
    gc(os, 9, "$ACADVER"); gc(os, 1, "AC1009");
    gc(os, 0, "ENDSEC");

    gc(os, 0, "SECTION");
    gc(os, 2, "TABLES");
    gc(os, 0, "TABLE");
    gc(os, 2, "LAYER");
    gc(os, 70, "3");
    gc(os, 0, "LAYER"); gc(os, 2, "0"); gc(os, 70, "0"); gc(os, 62, "7"); gc(os, 6, "CONTINUOUS");
    gc(os, 0, "LAYER"); gc(os, 2, "OUTLINE"); gc(os, 70, "0"); gc(os, 62, "1"); gc(os, 6, "CONTINUOUS");
    gc(os, 0, "LAYER"); gc(os, 2, "HOLES"); gc(os, 70, "0"); gc(os, 62, "3"); gc(os, 6, "CONTINUOUS");
    gc(os, 0, "ENDTAB");
    gc(os, 0, "ENDSEC");

    gc(os, 0, "SECTION");
    gc(os, 2, "ENTITIES");

    // 外轮廓
    if (p.shape == Plate::Shape::CIRCLE) {
        circle(os, "OUTLINE", 0.0, 0.0, p.diameter / 2.0);
    } else {
        rect_outline(os, p);
    }

    // 所有孔（自由孔 + 圆周孔）
    for (const auto& h : p.all_holes()) {
        circle(os, "HOLES", h.x, h.y, h.diameter / 2.0);
    }

    // 厚度标注
    double label_h = (p.shape == Plate::Shape::CIRCLE)
                         ? p.diameter * 0.05
                         : std::min(p.width, p.height) * 0.05;
    if (label_h <= 0.0) label_h = 1.0;
    text(os, "ANNOTATION", 0.0, -label_h * 2.0, label_h,
         "THICKNESS:" + fmt(p.thickness));

    gc(os, 0, "ENDSEC");
    gc(os, 0, "EOF");
    return os.str();
}

namespace {

// 一个 op 的参数标注字符串（dxf_in 读回靠它）
std::string op_label(const Op& op) {
    std::ostringstream os;
    os << "FREE3D ";
    if (op.kind == Op::Kind::ADD) os << "ADD";
    else if (op.kind == Op::Kind::CUT) os << "CUT";
    else os << "INT";
    switch (op.prim.kind) {
        case Prim::Kind::BOX: os << " BOX"; break;
        case Prim::Kind::CYLINDER: os << " CYL"; break;
        case Prim::Kind::CONE: os << " CONE"; break;
        case Prim::Kind::EXTRUDE: os << " EXT"; break;
        case Prim::Kind::REVOLVE: os << " REV"; break;
        case Prim::Kind::LOFT: os << " LOFT"; break;
        case Prim::Kind::SWEEP: os << " SWP"; break;
        case Prim::Kind::SPRING: os << " SPR"; break;
    }
    os << " " << op.prim.d1 << " " << op.prim.d2 << " " << op.prim.d3;
    if (op.prim.kind == Prim::Kind::SPRING) os << " " << op.prim.d4;
    os << " @" << op.prim.px << " " << op.prim.py << " " << op.prim.pz;
    if (op.prim_fillet > 0.0) os << " FILT " << op.prim_fillet;
    if (op.prim_chamfer > 0.0) os << " CHAM " << op.prim_chamfer;
    if (op.has_array)
        os << " ARR " << op.array_count << " " << op.array_dx << " " << op.array_dy
           << " " << op.array_dz;
    if (op.has_circ_array) os << " CIRC " << op.circ_count << " " << op.circ_total_deg;
    if (!op.mirror.empty()) os << " MIR " << op.mirror;
    return os.str();
}

// 画一个积木的俯视（XY）投影
// 矩形（可选圆角 fillet / 顶底倒角 chamfer）
void rect_detail(std::ostringstream& os, double x0, double y0, double w, double h,
                 double fillet, double chamfer) {
    if (fillet > 0.0 && fillet * 2 < w && fillet * 2 < h) {
        double r = fillet;
        line(os, "OUTLINE", x0 + r, y0, x0 + w - r, y0);
        line(os, "OUTLINE", x0 + w, y0 + r, x0 + w, y0 + h - r);
        line(os, "OUTLINE", x0 + w - r, y0 + h, x0 + r, y0 + h);
        line(os, "OUTLINE", x0, y0 + h - r, x0, y0 + r);
        arc(os, "OUTLINE", x0 + r, y0 + r, r, 180, 270);
        arc(os, "OUTLINE", x0 + w - r, y0 + r, r, 270, 360);
        arc(os, "OUTLINE", x0 + w - r, y0 + h - r, r, 0, 90);
        arc(os, "OUTLINE", x0 + r, y0 + h - r, r, 90, 180);
    } else if (chamfer > 0.0 && chamfer * 2 < w && chamfer * 2 < h) {
        double c = chamfer;
        line(os, "OUTLINE", x0, y0 + c, x0, y0 + h - c);          // 左竖
        line(os, "OUTLINE", x0 + w, y0 + c, x0 + w, y0 + h - c);  // 右竖
        line(os, "OUTLINE", x0 + c, y0, x0 + w - c, y0);          // 底边中
        line(os, "OUTLINE", x0 + c, y0 + h, x0 + w - c, y0 + h);  // 顶边中
        line(os, "OUTLINE", x0, y0 + c, x0 + c, y0);              // 底左斜
        line(os, "OUTLINE", x0 + w - c, y0, x0 + w, y0 + c);      // 底右斜
        line(os, "OUTLINE", x0, y0 + h - c, x0 + c, y0 + h);      // 顶左斜
        line(os, "OUTLINE", x0 + w - c, y0 + h, x0 + w, y0 + h - c); // 顶右斜
    } else {
        line(os, "OUTLINE", x0, y0, x0 + w, y0);
        line(os, "OUTLINE", x0 + w, y0, x0 + w, y0 + h);
        line(os, "OUTLINE", x0 + w, y0 + h, x0, y0 + h);
        line(os, "OUTLINE", x0, y0 + h, x0, y0);
    }
}

// view: 0=顶视(XY投影), 1=正视(XZ投影), 2=侧视(YZ投影)
void prim_projection(std::ostringstream& os, const Prim& p, int view,
                     double fillet, double chamfer) {
    switch (p.kind) {
        case Prim::Kind::BOX:
            if (view == 0) rect_detail(os, p.px, p.py, p.d1, p.d2, fillet, 0);
            else if (view == 1) rect_detail(os, p.px, p.pz, p.d1, p.d3, fillet, chamfer);
            else rect_detail(os, p.py, p.pz, p.d2, p.d3, fillet, chamfer);
            break;
        case Prim::Kind::CYLINDER:
            if (view == 0) circle(os, "OUTLINE", p.px, p.py, p.d1 / 2.0);
            else rect_detail(os, (view == 1 ? p.px : p.py), p.pz, p.d1, p.d2, 0, 0);
            break;
        case Prim::Kind::CONE:
            if (view == 0) circle(os, "OUTLINE", p.px, p.py, p.d1 / 2.0);
            else rect_detail(os, (view == 1 ? p.px : p.py), p.pz, p.d1, p.d3, 0, 0);
            break;
        case Prim::Kind::EXTRUDE:
        case Prim::Kind::REVOLVE:
        case Prim::Kind::LOFT:
        case Prim::Kind::SWEEP: {
            if (view == 0) {
                for (size_t i = 0; i + 1 < p.points.size(); i++)
                    line(os, "OUTLINE", p.px + p.points[i][0], p.py + p.points[i][1],
                         p.px + p.points[i + 1][0], p.py + p.points[i + 1][1]);
                if (p.points.size() >= 3)
                    line(os, "OUTLINE", p.px + p.points.back()[0], p.py + p.points.back()[1],
                         p.px + p.points[0][0], p.py + p.points[0][1]);
            } else {
                double lo = 1e18, hi = -1e18;
                for (const auto& pt : p.points) {
                    double v = (view == 1 ? pt[0] : pt[1]);
                    lo = std::min(lo, v); hi = std::max(hi, v);
                }
                if (view == 1) rect_detail(os, p.px + lo, p.pz, hi - lo, p.d1, 0, 0);
                else rect_detail(os, p.py + lo, p.pz, hi - lo, p.d1, 0, 0);
            }
            break;
        }
        case Prim::Kind::SPRING:
            if (view == 0) circle(os, "OUTLINE", p.px, p.py, p.d2 / 2.0);
            else rect_detail(os, (view == 1 ? p.px : p.py), p.pz, p.d2, p.d3 * p.d4, 0, 0);
            break;
    }
}

}  // namespace

std::string part_to_dxf(const Part& part) {
    std::ostringstream os;
    os << "999\nFree3D part DXF\n";

    gc(os, 0, "SECTION");
    gc(os, 2, "HEADER");
    gc(os, 9, "$ACADVER"); gc(os, 1, "AC1009");
    gc(os, 0, "ENDSEC");

    gc(os, 0, "SECTION");
    gc(os, 2, "TABLES");
    gc(os, 0, "TABLE");
    gc(os, 2, "LAYER");
    gc(os, 70, "3");
    gc(os, 0, "LAYER"); gc(os, 2, "0"); gc(os, 70, "0"); gc(os, 62, "7"); gc(os, 6, "CONTINUOUS");
    gc(os, 0, "LAYER"); gc(os, 2, "OUTLINE"); gc(os, 70, "0"); gc(os, 62, "1"); gc(os, 6, "CONTINUOUS");
    gc(os, 0, "LAYER"); gc(os, 2, "ANNOTATION"); gc(os, 70, "0"); gc(os, 62, "5"); gc(os, 6, "CONTINUOUS");
    gc(os, 0, "ENDTAB");
    gc(os, 0, "ENDSEC");

    gc(os, 0, "SECTION");
    gc(os, 2, "ENTITIES");

    // 俯视投影 + 参数标注
    double label_h = 1.0;
    double ty = 0.0;
    for (const auto& op : part.ops) {
        // 展开阵列，画每个实例的投影
        int lin = op.has_array ? std::max(1, op.array_count) : 1;
        int circ = op.has_circ_array ? std::max(1, op.circ_count) : 1;
        const double kPi = 3.14159265358979323846;
        for (int li = 0; li < lin; li++) {
            for (int ci = 0; ci < circ; ci++) {
                Prim pp = op.prim;
                pp.px += li * op.array_dx;
                pp.py += li * op.array_dy;
                pp.pz += li * op.array_dz;
                if (op.has_circ_array && ci > 0) {
                    double ang = ci * op.circ_total_deg / circ * kPi / 180.0;
                    double cx = std::cos(ang), sx = std::sin(ang);
                    for (auto& pt : pp.points) {
                        double x = pt[0], y = pt[1];
                        pt[0] = x * cx - y * sx;
                        pt[1] = x * sx + y * cx;
                    }
                    double x = pp.px, y = pp.py;
                    pp.px = x * cx - y * sx;
                    pp.py = x * sx + y * cx;
                }
                // 三视图：顶视 / 正视 / 侧视（横排，各自偏移），带圆角/倒角细节
                const double view_off = 50.0;
                prim_projection(os, pp, 0, op.prim_fillet, op.prim_chamfer);
                Prim pv1 = pp; pv1.px += view_off;
                prim_projection(os, pv1, 1, op.prim_fillet, op.prim_chamfer);
                Prim pv2 = pp; pv2.py += view_off * 2;
                prim_projection(os, pv2, 2, op.prim_fillet, op.prim_chamfer);
            }
        }
        // 参数标注（放在投影上方）
        text(os, "ANNOTATION", op.prim.px, ty - label_h * 3.0, label_h, op_label(op));
        // 额外轮廓标注
        if (!op.prim.points.empty()) {
            std::ostringstream pts;
            pts << "FREE3D PTS";
            for (const auto& pt : op.prim.points) pts << " " << pt[0] << "," << pt[1];
            text(os, "ANNOTATION", op.prim.px, ty - label_h * 5.0, label_h, pts.str());
        }
        if (!op.prim.points2.empty()) {
            std::ostringstream pts;
            pts << "FREE3D PTS2";
            for (const auto& pt : op.prim.points2) pts << " " << pt[0] << "," << pt[1];
            text(os, "ANNOTATION", op.prim.px, ty - label_h * 7.0, label_h, pts.str());
        }
        if (!op.prim.path.empty()) {
            std::ostringstream pts;
            pts << "FREE3D PATH";
            for (const auto& pt : op.prim.path) pts << " " << pt[0] << "," << pt[1] << "," << pt[2];
            text(os, "ANNOTATION", op.prim.px, ty - label_h * 9.0, label_h, pts.str());
        }
        ty -= label_h * 10.0;
    }

    // 顶级参数标注
    std::ostringstream top;
    top << "FREE3D TOP";
    if (part.fillet > 0.0) top << " FILT " << part.fillet;
    if (part.chamfer > 0.0) top << " CHAM " << part.chamfer;
    if (part.shell > 0.0) top << " SHELL " << part.shell;
    if (part.offset != 0.0) top << " OFF " << part.offset;
    if (part.draft > 0.0) top << " DRAFT " << part.draft;
    text(os, "ANNOTATION", 0.0, ty - label_h * 3.0, label_h, top.str());

    gc(os, 0, "ENDSEC");
    gc(os, 0, "EOF");
    return os.str();
}

}  // namespace free3d
