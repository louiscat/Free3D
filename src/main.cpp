#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>

#include "dxf_in.h"
#include "dxf_out.h"
#include "params.h"
#include "step_out.h"
#include "vision.h"

using namespace free3d;

namespace {

void usage() {
    std::cout <<
        "free3d — 二维图纸 → DXF → STEP 流水线\n\n"
        "用法:\n"
        "  free3d vision  --image <图> --key <apikey> [--model m] [--base-url u] --out <params.json>\n"
        "      图像 → 参数 JSON（DeepSeek 视觉识别）\n\n"
        "  free3d dxf-out --params <params.json> --out <plate.dxf>\n"
        "      参数 JSON → DXF（人工检查层）\n\n"
        "  free3d dxf-in  --dxf <plate.dxf> --out <params.json>\n"
        "      DXF → 参数 JSON（人工修改后读回）\n\n"
        "  free3d step    --params <params.json> --out <plate.step>\n"
        "      参数 JSON → STEP（OpenCascade 建模）\n\n"
        "  free3d pipe    --image <图> --key <apikey> [--model m] --out <plate.step> [--dxf d]\n"
        "      一键走通（自动生成并读回 DXF，用于自动化验证）\n\n"
        "apikey 也可用环境变量 DEEPSEEK_API_KEY 提供\n";
}

std::map<std::string, std::string> parse_args(int argc, char** argv, int start) {
    std::map<std::string, std::string> m;
    for (int i = start; i < argc; i++) {
        std::string a = argv[i];
        if (a.rfind("--", 0) != 0) continue;
        std::string key = a.substr(2);
        std::string val;
        auto eq = key.find('=');
        if (eq != std::string::npos) {
            val = key.substr(eq + 1);
            key = key.substr(0, eq);
        } else if (i + 1 < argc && std::string(argv[i + 1]).rfind("--", 0) != 0) {
            val = argv[++i];
        }
        m[key] = val;
    }
    return m;
}

bool read_text(const std::string& path, std::string* out) {
    std::ifstream in(path);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    *out = ss.str();
    return true;
}

bool write_text(const std::string& path, const std::string& s) {
    std::ofstream out(path);
    if (!out) return false;
    out << s;
    return true;
}

std::string get_or(const std::map<std::string, std::string>& m,
                   const std::string& k, const std::string& def = "") {
    auto it = m.find(k);
    return it == m.end() ? def : it->second;
}

std::string api_key(const std::map<std::string, std::string>& m) {
    std::string k = get_or(m, "key");
    if (k.empty()) {
        const char* e = std::getenv("DEEPSEEK_API_KEY");
        if (e) k = e;
    }
    return k;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        usage();
        return 1;
    }
    std::string cmd = argv[1];
    auto args = parse_args(argc, argv, 2);

    if (cmd == "prompt") {
        std::cout << builtin_part_prompt() << "\n";
        return 0;
    }

    if (cmd == "vision") {
        std::string image = get_or(args, "image");
        std::string key = api_key(args);
        std::string model = get_or(args, "model", "deepseek-flash");
        std::string base_url = get_or(args, "base-url");
        std::string part = get_or(args, "part", "plate");
        std::string out = get_or(args, "out");
        if (image.empty() || key.empty() || out.empty()) {
            std::cerr << "vision 需要 --image --key --out\n";
            return 1;
        }
        // 可选：自定义 prompt 文件
        std::string custom_prompt;
        std::string prompt_file = get_or(args, "prompt-file");
        if (!prompt_file.empty()) {
            if (!read_text(prompt_file, &custom_prompt)) {
                std::cerr << "cannot read prompt file: " << prompt_file << "\n";
                return 1;
            }
        }
        std::string err;
        std::string json_text;
        if (part == "part") {
            Part p;
            // 支持逗号分隔的多图（PDF 多页）
            std::vector<std::string> images;
            std::stringstream ss(image);
            std::string item;
            while (std::getline(ss, item, ',')) {
                if (!item.empty()) images.push_back(item);
            }
            bool ok = images.size() > 1
                          ? image_to_part_multi(images, key, model, base_url, &p, custom_prompt, &err)
                          : image_to_part(image, key, model, base_url, &p, custom_prompt, &err);
            if (!ok) {
                std::cerr << "vision failed: " << err << "\n";
                return 1;
            }
            json_text = p.to_json().dump(2);
        } else if (part == "pinheader") {
            PinHeader p;
            if (!image_to_pinheader(image, key, model, base_url, &p, &err)) {
                std::cerr << "vision failed: " << err << "\n";
                return 1;
            }
            json_text = p.to_json().dump(2);
        } else {
            Plate p;
            if (!image_to_plate(image, key, model, base_url, &p, &err)) {
                std::cerr << "vision failed: " << err << "\n";
                return 1;
            }
            json_text = p.to_json().dump(2);
        }
        if (!write_text(out, json_text)) {
            std::cerr << "cannot write " << out << "\n";
            return 1;
        }
        std::cout << "wrote " << out << "\n";
        return 0;
    }

    if (cmd == "dxf-out") {
        std::string params = get_or(args, "params");
        std::string out = get_or(args, "out");
        if (params.empty() || out.empty()) {
            std::cerr << "dxf-out 需要 --params --out\n";
            return 1;
        }
        std::string text;
        if (!read_text(params, &text)) {
            std::cerr << "cannot read " << params << "\n";
            return 1;
        }
        auto j = nlohmann::json::parse(text);
        std::string type = j.value("type", "plate");
        std::string dxf_text;
        if (type == "part") {
            Part p = Part::from_json(j);
            dxf_text = part_to_dxf(p);
        } else {
            Plate p = Plate::from_json(j);
            dxf_text = plate_to_dxf(p);
        }
        if (!write_text(out, dxf_text)) {
            std::cerr << "cannot write " << out << "\n";
            return 1;
        }
        std::cout << "wrote " << out << "\n";
        return 0;
    }

    if (cmd == "dxf-in") {
        std::string dxf = get_or(args, "dxf");
        std::string out = get_or(args, "out");
        std::string part_mode = get_or(args, "part");
        if (dxf.empty() || out.empty()) {
            std::cerr << "dxf-in 需要 --dxf --out\n";
            return 1;
        }
        std::string text;
        if (!read_text(dxf, &text)) {
            std::cerr << "cannot read " << dxf << "\n";
            return 1;
        }
        std::string json_text;
        if (part_mode == "1" || part_mode == "true") {
            json_text = dxf_to_part(text).to_json().dump(2);
        } else {
            json_text = dxf_to_plate(text).to_json().dump(2);
        }
        if (!write_text(out, json_text)) {
            std::cerr << "cannot write " << out << "\n";
            return 1;
        }
        std::cout << "wrote " << out << "\n";
        return 0;
    }

    if (cmd == "dxf2part") {
        std::string dxf = get_or(args, "dxf");
        std::string key = api_key(args);
        std::string model = get_or(args, "model", "deepseek-flash");
        std::string base_url = get_or(args, "base-url");
        std::string out = get_or(args, "out");
        if (dxf.empty() || key.empty() || out.empty()) {
            std::cerr << "dxf2part 需要 --dxf --key --out\n";
            return 1;
        }
        std::string geometry = file_to_geometry_text(dxf);
        if (geometry.empty()) {
            std::cerr << "cannot read geometry from " << dxf << "\n";
            return 1;
        }
        Part p;
        std::string err;
        if (!geometry_to_part(geometry, key, model, base_url, &p, "", &err)) {
            std::cerr << "dxf2part failed: " << err << "\n";
            return 1;
        }
        if (!write_text(out, p.to_json().dump(2))) {
            std::cerr << "cannot write " << out << "\n";
            return 1;
        }
        std::cout << "wrote " << out << "\n";
        return 0;
    }

    if (cmd == "step") {
        std::string params = get_or(args, "params");
        std::string out = get_or(args, "out");
        if (params.empty() || out.empty()) {
            std::cerr << "step 需要 --params --out\n";
            return 1;
        }
        std::string text;
        if (!read_text(params, &text)) {
            std::cerr << "cannot read " << params << "\n";
            return 1;
        }
        auto j = nlohmann::json::parse(text);
        std::string type = j.value("type", "plate");
        std::string err;
        bool ok = false;
        if (type == "part") {
            Part p = Part::from_json(j);
            ok = part_to_step(p, out, &err);
        } else if (type == "pinheader") {
            PinHeader p = PinHeader::from_json(j);
            ok = pinheader_to_step(p, out, &err);
        } else {
            Plate p = Plate::from_json(j);
            ok = plate_to_step(p, out, &err);
        }
        if (!ok) {
            std::cerr << "step failed: " << err << "\n";
            return 1;
        }
        std::cout << "wrote " << out << "\n";
        return 0;
    }

    if (cmd == "step2obj") {
        std::string step = get_or(args, "step");
        std::string out = get_or(args, "out");
        if (step.empty() || out.empty()) {
            std::cerr << "step2obj 需要 --step --out\n";
            return 1;
        }
        std::string err;
        if (!step_to_obj(step, out, &err)) {
            std::cerr << "step2obj failed: " << err << "\n";
            return 1;
        }
        std::cout << "wrote " << out << "\n";
        return 0;
    }

    if (cmd == "pipe") {
        std::string image = get_or(args, "image");
        std::string key = api_key(args);
        std::string model = get_or(args, "model", "deepseek-flash");
        std::string base_url = get_or(args, "base-url");
        std::string out = get_or(args, "out");
        std::string dxf = get_or(args, "dxf", "plate.dxf");
        if (image.empty() || key.empty() || out.empty()) {
            std::cerr << "pipe 需要 --image --key --out\n";
            return 1;
        }
        Plate p;
        std::string err;
        if (!image_to_plate(image, key, model, base_url, &p, &err)) {
            std::cerr << "vision failed: " << err << "\n";
            return 1;
        }
        if (!write_text(dxf, plate_to_dxf(p))) {
            std::cerr << "cannot write " << dxf << "\n";
            return 1;
        }
        // 读回（模拟人工确认后的结果，此处直接读回）
        std::string dxf_text;
        if (!read_text(dxf, &dxf_text)) {
            std::cerr << "cannot read " << dxf << "\n";
            return 1;
        }
        Plate p2 = dxf_to_plate(dxf_text);
        if (!plate_to_step(p2, out, &err)) {
            std::cerr << "step failed: " << err << "\n";
            return 1;
        }
        std::cout << "wrote " << dxf << " and " << out << "\n";
        return 0;
    }

    std::cerr << "unknown command: " << cmd << "\n\n";
    usage();
    return 1;
}
