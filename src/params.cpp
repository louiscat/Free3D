#include "params.h"

#include <cmath>

namespace free3d {

namespace {
constexpr double kPi = 3.14159265358979323846;
}

nlohmann::json Hole::to_json() const {
    return nlohmann::json{{"x", x}, {"y", y}, {"diameter", diameter}};
}

Hole Hole::from_json(const nlohmann::json& j) {
    Hole h;
    h.x = j.value("x", 0.0);
    h.y = j.value("y", 0.0);
    h.diameter = j.value("diameter", 0.0);
    return h;
}

nlohmann::json BoltCircle::to_json() const {
    return nlohmann::json{{"pcd", pcd},
                          {"count", count},
                          {"hole_diameter", hole_diameter},
                          {"start_angle", start_angle_deg}};
}

BoltCircle BoltCircle::from_json(const nlohmann::json& j) {
    BoltCircle bc;
    bc.pcd = j.value("pcd", 0.0);
    bc.count = j.value("count", 0);
    bc.hole_diameter = j.value("hole_diameter", 0.0);
    bc.start_angle_deg = j.value("start_angle", 0.0);
    return bc;
}

std::vector<Hole> BoltCircle::expand() const {
    std::vector<Hole> result;
    if (count <= 0 || pcd <= 0.0 || hole_diameter <= 0.0) return result;
    const double r = pcd / 2.0;
    for (int i = 0; i < count; i++) {
        double ang = (start_angle_deg + 360.0 * i / count) * kPi / 180.0;
        Hole h;
        h.x = r * std::cos(ang);
        h.y = r * std::sin(ang);
        h.diameter = hole_diameter;
        result.push_back(h);
    }
    return result;
}

nlohmann::json Plate::to_json() const {
    nlohmann::json j;
    j["shape"] = (shape == Shape::CIRCLE) ? "circle" : "rect";
    j["width"] = width;
    j["height"] = height;
    j["diameter"] = diameter;
    j["thickness"] = thickness;
    j["holes"] = nlohmann::json::array();
    for (const auto& h : holes) j["holes"].push_back(h.to_json());
    j["bolt_circles"] = nlohmann::json::array();
    for (const auto& bc : bolt_circles) j["bolt_circles"].push_back(bc.to_json());
    j["edge_fillet"] = edge_fillet;
    j["edge_chamfer"] = edge_chamfer;
    return j;
}

Plate Plate::from_json(const nlohmann::json& j) {
    Plate p;
    std::string s = j.value("shape", "rect");
    p.shape = (s == "circle") ? Shape::CIRCLE : Shape::RECT;
    p.width = j.value("width", 0.0);
    p.height = j.value("height", 0.0);
    p.diameter = j.value("diameter", 0.0);
    p.thickness = j.value("thickness", 0.0);
    if (j.contains("holes") && j["holes"].is_array()) {
        for (const auto& hj : j["holes"]) p.holes.push_back(Hole::from_json(hj));
    }
    if (j.contains("bolt_circles") && j["bolt_circles"].is_array()) {
        for (const auto& bj : j["bolt_circles"])
            p.bolt_circles.push_back(BoltCircle::from_json(bj));
    }
    p.edge_fillet = j.value("edge_fillet", 0.0);
    p.edge_chamfer = j.value("edge_chamfer", 0.0);
    return p;
}

std::vector<Hole> Plate::all_holes() const {
    std::vector<Hole> result = holes;
    for (const auto& bc : bolt_circles) {
        auto hs = bc.expand();
        result.insert(result.end(), hs.begin(), hs.end());
    }
    return result;
}

bool Plate::valid(std::string* err) const {
    auto fail = [&](const std::string& m) {
        if (err) *err = m;
        return false;
    };
    if (thickness <= 0.0) return fail("thickness must be > 0");
    if (shape == Shape::CIRCLE) {
        if (diameter <= 0.0) return fail("circular plate: diameter must be > 0");
    } else {
        if (width <= 0.0 || height <= 0.0) return fail("rect plate: width/height must be > 0");
    }
    for (const auto& h : holes) {
        if (h.diameter <= 0.0) return fail("hole diameter must be > 0");
    }
    for (const auto& bc : bolt_circles) {
        if (bc.pcd <= 0.0 || bc.count <= 0 || bc.hole_diameter <= 0.0)
            return fail("bolt_circle needs pcd>0, count>0, hole_diameter>0");
    }
    if (edge_fillet < 0.0 || edge_chamfer < 0.0)
        return fail("edge_fillet/edge_chamfer must be >= 0");
    if (edge_fillet > 0.0 && edge_chamfer > 0.0)
        return fail("edge_fillet and edge_chamfer are mutually exclusive");
    return true;
}

nlohmann::json PinHeader::to_json() const {
    nlohmann::json j;
    j["type"] = "pinheader";
    j["housing_length"] = housing_length;
    j["housing_width"] = housing_width;
    j["housing_height"] = housing_height;
    j["pin_count"] = pin_count;
    j["pin_pitch"] = pin_pitch;
    j["pin_section"] = pin_section;
    j["pin_top"] = pin_top;
    j["pin_bottom"] = pin_bottom;
    return j;
}

PinHeader PinHeader::from_json(const nlohmann::json& j) {
    PinHeader p;
    p.housing_length = j.value("housing_length", 0.0);
    p.housing_width = j.value("housing_width", 0.0);
    p.housing_height = j.value("housing_height", 0.0);
    p.pin_count = j.value("pin_count", 0);
    p.pin_pitch = j.value("pin_pitch", 0.0);
    p.pin_section = j.value("pin_section", 0.0);
    p.pin_top = j.value("pin_top", 0.0);
    p.pin_bottom = j.value("pin_bottom", 0.0);
    return p;
}

bool PinHeader::valid(std::string* err) const {
    auto fail = [&](const std::string& m) {
        if (err) *err = m;
        return false;
    };
    if (housing_length <= 0.0 || housing_width <= 0.0 || housing_height <= 0.0)
        return fail("housing dims must be > 0");
    if (pin_count <= 0 || pin_pitch <= 0.0 || pin_section <= 0.0)
        return fail("pin params must be > 0");
    if (pin_top <= 0.0 && pin_bottom <= 0.0)
        return fail("pin must protrude at least on one side");
    return true;
}

nlohmann::json Part::to_json() const {
    nlohmann::json j;
    j["type"] = "part";
    j["ops"] = nlohmann::json::array();
    for (const auto& op : ops) {
        nlohmann::json oj;
        switch (op.kind) {
            case Op::Kind::ADD: oj["op"] = "add"; break;
            case Op::Kind::CUT: oj["op"] = "cut"; break;
            case Op::Kind::INTERSECT: oj["op"] = "intersect"; break;
        }
        switch (op.prim.kind) {
            case Prim::Kind::BOX: oj["shape"] = "box"; break;
            case Prim::Kind::CYLINDER: oj["shape"] = "cylinder"; break;
            case Prim::Kind::CONE: oj["shape"] = "cone"; break;
            case Prim::Kind::EXTRUDE: oj["shape"] = "extrude"; break;
            case Prim::Kind::SPRING: oj["shape"] = "spring"; break;
            case Prim::Kind::REVOLVE: oj["shape"] = "revolve"; break;
            case Prim::Kind::LOFT: oj["shape"] = "loft"; break;
            case Prim::Kind::SWEEP: oj["shape"] = "sweep"; break;
        }
        if (op.prim.kind == Prim::Kind::SPRING) {
            oj["dim"] = {op.prim.d1, op.prim.d2, op.prim.d3, op.prim.d4};
        } else {
            oj["dim"] = {op.prim.d1, op.prim.d2, op.prim.d3};
        }
        oj["pos"] = {op.prim.px, op.prim.py, op.prim.pz};
        if (op.prim.kind == Prim::Kind::EXTRUDE || op.prim.kind == Prim::Kind::REVOLVE ||
            op.prim.kind == Prim::Kind::LOFT || op.prim.kind == Prim::Kind::SWEEP) {
            oj["points"] = nlohmann::json::array();
            for (const auto& pt : op.prim.points) {
                oj["points"].push_back({pt[0], pt[1]});
            }
            if (op.prim.kind == Prim::Kind::LOFT) {
                oj["points2"] = nlohmann::json::array();
                for (const auto& pt : op.prim.points2) {
                    oj["points2"].push_back({pt[0], pt[1]});
                }
            }
            if (op.prim.kind == Prim::Kind::SWEEP) {
                oj["path"] = nlohmann::json::array();
                for (const auto& pt : op.prim.path) {
                    oj["path"].push_back({pt[0], pt[1], pt[2]});
                }
            }
        }
        if (op.has_array) {
            oj["array"] = {op.array_count, op.array_dx, op.array_dy, op.array_dz};
        }
        if (op.has_circ_array) {
            oj["circ_array"] = {op.circ_count, op.circ_total_deg};
        }
        if (!op.mirror.empty()) {
            oj["mirror"] = op.mirror;
        }
        if (op.prim_fillet > 0.0) oj["fillet"] = op.prim_fillet;
        if (op.prim_chamfer > 0.0) oj["chamfer"] = op.prim_chamfer;
        j["ops"].push_back(oj);
    }
    j["fillet"] = fillet;
    j["chamfer"] = chamfer;
    j["shell"] = shell;
    j["offset"] = offset;
    j["draft"] = draft;
    return j;
}

Part Part::from_json(const nlohmann::json& j) {
    Part p;
    if (j.contains("ops") && j["ops"].is_array()) {
        for (const auto& oj : j["ops"]) {
            Op op;
            std::string op_str = oj.value("op", "add");
            if (op_str == "cut") op.kind = Op::Kind::CUT;
            else if (op_str == "intersect") op.kind = Op::Kind::INTERSECT;
            else op.kind = Op::Kind::ADD;
            std::string shape = oj.value("shape", "box");
            if (shape == "cylinder") op.prim.kind = Prim::Kind::CYLINDER;
            else if (shape == "cone") op.prim.kind = Prim::Kind::CONE;
            else if (shape == "extrude") op.prim.kind = Prim::Kind::EXTRUDE;
            else if (shape == "spring") op.prim.kind = Prim::Kind::SPRING;
            else if (shape == "revolve") op.prim.kind = Prim::Kind::REVOLVE;
            else if (shape == "loft") op.prim.kind = Prim::Kind::LOFT;
            else if (shape == "sweep") op.prim.kind = Prim::Kind::SWEEP;
            else op.prim.kind = Prim::Kind::BOX;
            if ((op.prim.kind == Prim::Kind::EXTRUDE || op.prim.kind == Prim::Kind::REVOLVE ||
                 op.prim.kind == Prim::Kind::LOFT || op.prim.kind == Prim::Kind::SWEEP) &&
                oj.contains("points") && oj["points"].is_array()) {
                for (const auto& pt : oj["points"]) {
                    if (pt.is_array() && pt.size() >= 2)
                        op.prim.points.push_back({pt[0].get<double>(), pt[1].get<double>()});
                }
            }
            if (op.prim.kind == Prim::Kind::LOFT && oj.contains("points2") &&
                oj["points2"].is_array()) {
                for (const auto& pt : oj["points2"]) {
                    if (pt.is_array() && pt.size() >= 2)
                        op.prim.points2.push_back({pt[0].get<double>(), pt[1].get<double>()});
                }
            }
            if (op.prim.kind == Prim::Kind::SWEEP && oj.contains("path") &&
                oj["path"].is_array()) {
                for (const auto& pt : oj["path"]) {
                    if (pt.is_array() && pt.size() >= 3)
                        op.prim.path.push_back({pt[0].get<double>(), pt[1].get<double>(),
                                                pt[2].get<double>()});
                }
            }
            if (oj.contains("dim") && oj["dim"].is_array()) {
                if (oj["dim"].size() >= 1) op.prim.d1 = oj["dim"][0].get<double>();
                if (oj["dim"].size() >= 2) op.prim.d2 = oj["dim"][1].get<double>();
                if (oj["dim"].size() >= 3) op.prim.d3 = oj["dim"][2].get<double>();
                if (oj["dim"].size() >= 4) op.prim.d4 = oj["dim"][3].get<double>();
            }
            if (oj.contains("pos") && oj["pos"].is_array()) {
                if (oj["pos"].size() >= 1) op.prim.px = oj["pos"][0].get<double>();
                if (oj["pos"].size() >= 2) op.prim.py = oj["pos"][1].get<double>();
                if (oj["pos"].size() >= 3) op.prim.pz = oj["pos"][2].get<double>();
            }
            if (oj.contains("array") && oj["array"].is_array() && oj["array"].size() >= 2) {
                op.has_array = true;
                op.array_count = oj["array"][0].get<int>();
                op.array_dx = oj["array"][1].get<double>();
                op.array_dy = (oj["array"].size() > 2) ? oj["array"][2].get<double>() : 0.0;
                op.array_dz = (oj["array"].size() > 3) ? oj["array"][3].get<double>() : 0.0;
            }
            if (oj.contains("circ_array") && oj["circ_array"].is_array() &&
                oj["circ_array"].size() >= 2) {
                op.has_circ_array = true;
                op.circ_count = oj["circ_array"][0].get<int>();
                op.circ_total_deg = oj["circ_array"][1].get<double>();
            }
            op.mirror = oj.value("mirror", "");
            op.prim_fillet = oj.value("fillet", 0.0);
            op.prim_chamfer = oj.value("chamfer", 0.0);
            p.ops.push_back(op);
        }
    }
    p.fillet = j.value("fillet", 0.0);
    p.chamfer = j.value("chamfer", 0.0);
    p.shell = j.value("shell", 0.0);
    p.offset = j.value("offset", 0.0);
    p.draft = j.value("draft", 0.0);
    return p;
}

bool Part::valid(std::string* err) const {
    auto fail = [&](const std::string& m) {
        if (err) *err = m;
        return false;
    };
    if (ops.empty()) return fail("part has no ops");
    if (ops[0].kind != Op::Kind::ADD) return fail("first op must be ADD (base)");
    if (fillet < 0.0 || chamfer < 0.0) return fail("fillet/chamfer must be >= 0");
    return true;
}

Part Plate::to_part() const {
    Part part;
    Op base;
    base.kind = Op::Kind::ADD;
    if (shape == Shape::CIRCLE) {
        base.prim.kind = Prim::Kind::CYLINDER;
        base.prim.d1 = diameter;
        base.prim.d2 = thickness;
    } else {
        base.prim.kind = Prim::Kind::BOX;
        base.prim.d1 = width;
        base.prim.d2 = height;
        base.prim.d3 = thickness;
    }
    part.ops.push_back(base);

    for (const auto& h : all_holes()) {
        Op cut;
        cut.kind = Op::Kind::CUT;
        cut.prim.kind = Prim::Kind::CYLINDER;
        cut.prim.d1 = h.diameter;
        cut.prim.d2 = thickness + 2.0;  // 贯穿
        cut.prim.px = h.x;
        cut.prim.py = h.y;
        cut.prim.pz = -1.0;
        part.ops.push_back(cut);
    }

    part.fillet = edge_fillet;
    part.chamfer = edge_chamfer;
    return part;
}

Part PinHeader::to_part() const {
    Part part;
    Op housing;
    housing.kind = Op::Kind::ADD;
    housing.prim.kind = Prim::Kind::BOX;
    housing.prim.d1 = housing_length;
    housing.prim.d2 = housing_width;
    housing.prim.d3 = housing_height;
    part.ops.push_back(housing);

    Op pin;
    pin.kind = Op::Kind::ADD;
    pin.prim.kind = Prim::Kind::BOX;
    pin.prim.d1 = pin_section;
    pin.prim.d2 = pin_section;
    pin.prim.d3 = pin_bottom + housing_height + pin_top;
    pin.prim.px = pin_pitch * 0.5 - pin_section / 2.0;
    pin.prim.py = (housing_width - pin_section) / 2.0;
    pin.prim.pz = -pin_bottom;
    pin.has_array = true;
    pin.array_count = pin_count;
    pin.array_dx = pin_pitch;
    part.ops.push_back(pin);

    return part;
}

}  // namespace free3d
