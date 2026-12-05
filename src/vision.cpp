#include "vision.h"

#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <cctype>
#include <fstream>
#include <sstream>

namespace free3d {

namespace {

// 读取文件为二进制字符串
bool read_file(const std::string& path, std::string* out, std::string* err) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        if (err) *err = "cannot open image: " + path;
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    *out = ss.str();
    return true;
}

// base64 编码
std::string base64_encode(const std::string& data) {
    static const char* tbl =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((data.size() + 2) / 3 * 4);
    size_t i = 0;
    while (i + 2 < data.size()) {
        unsigned n = (static_cast<unsigned char>(data[i]) << 16) |
                     (static_cast<unsigned char>(data[i + 1]) << 8) |
                     static_cast<unsigned char>(data[i + 2]);
        out += tbl[(n >> 18) & 63];
        out += tbl[(n >> 12) & 63];
        out += tbl[(n >> 6) & 63];
        out += tbl[n & 63];
        i += 3;
    }
    size_t rem = data.size() - i;
    if (rem == 1) {
        unsigned n = static_cast<unsigned char>(data[i]) << 16;
        out += tbl[(n >> 18) & 63];
        out += tbl[(n >> 12) & 63];
        out += "==";
    } else if (rem == 2) {
        unsigned n = (static_cast<unsigned char>(data[i]) << 16) |
                     (static_cast<unsigned char>(data[i + 1]) << 8);
        out += tbl[(n >> 18) & 63];
        out += tbl[(n >> 12) & 63];
        out += tbl[(n >> 6) & 63];
        out += '=';
    }
    return out;
}

// 从文件扩展名推断 mime
std::string mime_of(const std::string& path) {
    auto dot = path.find_last_of('.');
    if (dot == std::string::npos) return "image/png";
    std::string ext = path.substr(dot + 1);
    for (auto& c : ext) c = static_cast<char>(std::tolower(c));
    if (ext == "jpg" || ext == "jpeg") return "image/jpeg";
    if (ext == "png") return "image/png";
    if (ext == "webp") return "image/webp";
    return "image/png";
}

// libcurl 写回调
size_t write_cb(void* ptr, size_t size, size_t nmemb, void* userdata) {
    size_t total = size * nmemb;
    static_cast<std::string*>(userdata)->append(static_cast<char*>(ptr), total);
    return total;
}

// 从模型回复文本中提取 JSON 对象（去掉 ```json 等包裹）
std::string extract_json(const std::string& s) {
    auto b = s.find('{');
    auto e = s.rfind('}');
    if (b == std::string::npos || e == std::string::npos || e < b) return s;
    return s.substr(b, e - b + 1);
}

// 调 DeepSeek 视觉模型，返回模型输出的文本内容
bool call_vision(const std::vector<std::string>& image_paths, const std::string& prompt,
                 const std::string& api_key, const std::string& model,
                 const std::string& base_url, std::string* content_out,
                 std::string* err) {
    nlohmann::json body;
    body["model"] = model;
    body["messages"] = nlohmann::json::array();
    nlohmann::json user_msg;
    user_msg["role"] = "user";
    user_msg["content"] = nlohmann::json::array();
    user_msg["content"].push_back({{"type", "text"}, {"text", prompt}});
    for (const auto& image_path : image_paths) {
        std::string raw;
        if (!read_file(image_path, &raw, err)) return false;
        std::string data_url = "data:" + mime_of(image_path) + ";base64," + base64_encode(raw);
        user_msg["content"].push_back(
            {{"type", "image_url"}, {"image_url", {{"url", data_url}}}});
    }
    body["messages"].push_back(user_msg);
    body["temperature"] = 0.0;

    std::string url =
        (base_url.empty() ? "https://api.deepseek.com" : base_url) + "/chat/completions";

    CURL* curl = curl_easy_init();
    if (!curl) {
        if (err) *err = "curl init failed";
        return false;
    }
    std::string response;
    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    std::string auth = "Authorization: Bearer " + api_key;
    headers = curl_slist_append(headers, auth.c_str());

    std::string payload = body.dump();
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payload.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 300L);

    CURLcode rc = curl_easy_perform(curl);
    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    curl_easy_cleanup(curl);
    curl_slist_free_all(headers);

    if (rc != CURLE_OK) {
        if (err) *err = std::string("curl error: ") + curl_easy_strerror(rc);
        return false;
    }
    if (http_code != 200) {
        if (err) *err = "HTTP " + std::to_string(http_code) + ": " + response;
        return false;
    }
    try {
        auto resp = nlohmann::json::parse(response);
        *content_out = resp["choices"][0]["message"]["content"].get<std::string>();
        return true;
    } catch (const std::exception& e) {
        if (err) *err = std::string("failed to parse response: ") + e.what() + "\n" + response;
        return false;
    }
}

// 纯文本调用（无图片）：几何实体文本 → 积木清单
bool call_llm_text(const std::string& prompt,
                   const std::string& api_key, const std::string& model,
                   const std::string& base_url, std::string* content_out,
                   std::string* err) {
    nlohmann::json body;
    body["model"] = model;
    body["messages"] = nlohmann::json::array();
    body["messages"].push_back({{"role", "user"}, {"content", prompt}});
    body["temperature"] = 0.0;

    std::string url =
        (base_url.empty() ? "https://api.deepseek.com" : base_url) + "/chat/completions";

    CURL* curl = curl_easy_init();
    if (!curl) {
        if (err) *err = "curl init failed";
        return false;
    }
    std::string response;
    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    std::string auth = "Authorization: Bearer " + api_key;
    headers = curl_slist_append(headers, auth.c_str());
    std::string payload = body.dump();
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payload.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 300L);
    CURLcode rc = curl_easy_perform(curl);
    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    curl_easy_cleanup(curl);
    curl_slist_free_all(headers);

    if (rc != CURLE_OK) {
        if (err) *err = std::string("curl error: ") + curl_easy_strerror(rc);
        return false;
    }
    if (http_code != 200) {
        if (err) *err = "HTTP " + std::to_string(http_code) + ": " + response;
        return false;
    }
    try {
        auto resp = nlohmann::json::parse(response);
        *content_out = resp["choices"][0]["message"]["content"].get<std::string>();
        return true;
    } catch (const std::exception& e) {
        if (err) *err = std::string("failed to parse response: ") + e.what() + "\n" + response;
        return false;
    }
}

}  // namespace

bool image_to_plate(const std::string& image_path,
                    const std::string& api_key,
                    const std::string& model,
                    const std::string& base_url,
                    Plate* out,
                    std::string* err) {
    const std::string prompt =
        "你是工程图纸识别助手。请分析图中的零件二维图纸，识别外轮廓、通孔、圆周孔阵列和倒角/圆角。\n"
        "只输出一个 JSON 对象，不要输出任何其他文字或 markdown，格式如下：\n"
        "{\n"
        "  \"shape\": \"rect\" 或 \"circle\",\n"
        "  \"width\": 矩形宽(仅rect需要，单位mm),\n"
        "  \"height\": 矩形高(仅rect需要),\n"
        "  \"diameter\": 圆直径(仅circle需要),\n"
        "  \"thickness\": 板厚(图纸中 THICKNESS / 厚度 / t= 后面的数值，务必读出来；实在没有才填0),\n"
        "  \"holes\": [{\"x\": 圆心x, \"y\": 圆心y, \"diameter\": 孔径}],\n"
        "  \"bolt_circles\": [{\"pcd\": 节圆直径, \"count\": 孔数, \"hole_diameter\": 孔径, \"start_angle\": 0}],\n"
        "  \"edge_fillet\": 外轮廓圆角半径(无则0),\n"
        "  \"edge_chamfer\": 外轮廓倒角尺寸(无则0)\n"
        "}\n"
        "规则：\n"
        "- 中心孔（在圆心处的大孔）放入 holes，坐标为 (0,0)。\n"
        "- 圆周均布的螺栓孔（法兰）用 bolt_circles，不要逐个列进 holes。\n"
        "- 矩形四角圆角填 edge_fillet，四角倒角填 edge_chamfer。\n"
        "坐标原点取零件外轮廓的左下角(矩形)或圆心(圆形)。\n"
        "重要：优先读取图中标注的尺寸数字，不要用视觉比例估计；只有当图中确实没有某个尺寸时，才按比例合理估计。";

    std::string content;
    if (!call_vision(std::vector<std::string>{image_path}, prompt, api_key, model, base_url, &content, err))
        return false;
    try {
        *out = Plate::from_json(nlohmann::json::parse(extract_json(content)));
        return true;
    } catch (const std::exception& e) {
        if (err) *err = std::string("failed to parse model output: ") + e.what() + "\n" + content;
        return false;
    }
}

bool image_to_pinheader(const std::string& image_path,
                        const std::string& api_key,
                        const std::string& model,
                        const std::string& base_url,
                        PinHeader* out,
                        std::string* err) {
    const std::string prompt =
        "你是电子元器件图纸识别助手。请分析图中的排针(PIN header)规格书/图纸，提取尺寸。\n"
        "只输出一个 JSON 对象，不要输出任何其他文字或 markdown，格式如下：\n"
        "{\n"
        "  \"type\": \"pinheader\",\n"
        "  \"housing_length\": 塑料座长(沿针排列方向，单位mm),\n"
        "  \"housing_width\": 塑料座宽(单位mm),\n"
        "  \"housing_height\": 塑料座高(塑高，单位mm),\n"
        "  \"pin_count\": 针数,\n"
        "  \"pin_pitch\": 针间距(PIN距，单位mm),\n"
        "  \"pin_section\": 方针截面边长(方0.64即0.64，单位mm),\n"
        "  \"pin_top\": 针在塑料座上方伸出的长度(单位mm),\n"
        "  \"pin_bottom\": 针在塑料座下方伸出的长度(单位mm)\n"
        "}\n"
        "规则：优先读取图中标注的尺寸数字。若某尺寸未直接标注：塑料座长≈针距×针数；针总长=上方伸出+塑高+下方伸出。"
        "PCB钻孔直径(如ø1.02)不是针直径，不要用它。";

    std::string content;
    if (!call_vision(std::vector<std::string>{image_path}, prompt, api_key, model, base_url, &content, err))
        return false;
    try {
        *out = PinHeader::from_json(nlohmann::json::parse(extract_json(content)));
        return true;
    } catch (const std::exception& e) {
        if (err) *err = std::string("failed to parse model output: ") + e.what() + "\n" + content;
        return false;
    }
}

std::string builtin_part_prompt() {
    return
        "你是机械零件图纸识别助手。图纸通常包含三视图（俯视图、正视图、侧视图），请先识别各视图方向再分析。\n"
        "第一步：先判断这是什么零件类型（排针/法兰/板件/轴/螺丝/支架/连接器/弹簧/磁芯...），建立整体认知。\n"
        "第二步：综合三视图把零件分解成积木清单。俯视图给长宽(XY)，正视图给长高(XZ)，侧视图给宽高(YZ)。识别每个尺寸时，用三视图之间的对应关系 + 图纸比例校验尺寸是否自洽。\n"
        "比例校验方法（重要，能大幅降低读错尺寸的概率）：\n"
        "- 先读图纸里明确标注的尺寸（最可靠），作为基准。\n"
        "- 未标注的尺寸，用比例关系推算：如排针「塑料座长≈针数×针距」；法兰「螺栓孔在节圆上均布」；轴「总长=各段之和」；「针总长=塑高+上方伸出+下方伸出」。\n"
        "- 若某个读到的尺寸和整体比例明显矛盾（比如和基准差了几十倍），说明读错了，以比例关系为准修正。\n"
        "- 输出前自查：各尺寸之间比例是否自洽？相邻特征的尺寸是否协调（不会一个大一个小得不合理）？\n"
        "积木类型：box 方块(dim=[长X,宽Y,高Z])；cylinder 圆柱(dim=[直径,高])；cone 圆台(dim=[底径,顶径,高]，顶径=0是圆锥)；extrude 拉伸体(任意2D多边形轮廓，points=[[x,y],...] 加 dim=[高])；revolve 旋转体(points=[[r,z],...] 半截面绕Z轴旋转，dim=[角度度]默认360)；loft 放样(points=截面1、points2=截面2，dim=[两截面高度差])；sweep 扫掠(points=截面轮廓，path=[[x,y,z],...]空间路径)；spring 螺旋弹簧(dim=[线径,中径,圈数,螺距])。\n"
        "操作：add 加积木(基体/凸台)；cut 减积木(挖孔/槽)。\n"
        "只输出一个 JSON 对象，格式：\n"
        "{\n"
        "  \"type\": \"part\",\n"
        "  \"ops\": [\n"
        "    {\"op\": \"add\", \"shape\": \"box\", \"dim\": [10.16, 2.5, 2.5], \"pos\": [0, 0, 0], \"fillet\": 0.4},\n"
        "    {\"op\": \"add\", \"shape\": \"box\", \"dim\": [0.64, 0.64, 11.5], \"pos\": [0.95, 0.93, -3.0], \"chamfer\": 0.2, \"array\": [4, 2.54, 0, 0]}\n"
        "  ],\n"
        "  \"fillet\": 0,\n"
        "  \"chamfer\": 0\n"
        "}\n"
        "规则：\n"
        "1. 第一个 op 是 add，是零件主体(最大的一块)，放 pos [0,0,0]。\n"
        "2. pos：box 是左下角坐标，cylinder 是底面圆心坐标。\n"
        "3. 通孔用 cut cylinder，直径=孔径，高=板厚+2(保证贯穿)，z 坐标取 -1。\n"
        "4. 多个相同且等间距的特征(如排针的多根针、一排孔)用 array 线性阵列 array=[数量,X间距,Y间距,Z间距]，不要逐个列出。\n"
        "4.5. 圆周均布的特征(如法兰螺栓孔、齿轮齿)用 circ_array=[数量,总角度度] 圆周阵列(绕Z轴过原点)，第一个实例放 pos。\n"
        "4.6. 对称零件只画一半，另一半用 mirror=\"x\"(关于YZ平面)/\"y\"/\"z\"。\n"
        "4.7. 取两个体的公共部分用 op=\"intersect\"(求交)。\n"
        "5. 尺寸优先读图纸标注(单位mm)并用比例自洽校验；未标注按比例合理推算。\n"
        "6. 每个 op 可选带 fillet(棱边圆角半径)和 chamfer(两端倒角尺寸)。\n"
        "7. 重要——完整还原细节，不要只给粗糙外形：\n"
        "   图纸未标注但实际零件常有的细节(棱边圆角、针/销/轴的端部导向倒角、防脱台阶、定位凸台、凹槽等)，\n"
        "   要根据机械设计常识主动补上合理的尺寸。输出前请自查：这个零件还有哪些常见的结构细节没有体现？如有，补上。\n"
        "8. 零件整体的外轮廓圆角填顶级 fillet，倒角填顶级 chamfer；没有填 0。\n"
        "9. 壳体/盒体零件抽壳时填顶级 shell=壁厚(底面开口)；不是壳体填 0。\n"
        "10. 需要整体缩放时填顶级 offset(正=膨胀，负=收缩)；需要侧面倾斜时填顶级 draft=拔模角(度)。";
}

bool image_to_part(const std::string& image_path,
                   const std::string& api_key,
                   const std::string& model,
                   const std::string& base_url,
                   Part* out,
                   const std::string& custom_prompt,
                   std::string* err) {
    const std::string prompt = custom_prompt.empty() ? builtin_part_prompt() : custom_prompt;
    std::string content;
    if (!call_vision(std::vector<std::string>{image_path}, prompt, api_key, model, base_url, &content, err))
        return false;
    try {
        *out = Part::from_json(nlohmann::json::parse(extract_json(content)));
        return true;
    } catch (const std::exception& e) {
        if (err) *err = std::string("failed to parse model output: ") + e.what() + "\n" + content;
        return false;
    }
}

bool image_to_part_multi(const std::vector<std::string>& image_paths,
                         const std::string& api_key,
                         const std::string& model,
                         const std::string& base_url,
                         Part* out,
                         const std::string& custom_prompt,
                         std::string* err) {
    const std::string builtin_prompt =
        "这些是同一文档的多页图片（如 PDF 规格书的各页）。请先找出包含零件图纸的那一页（有外形尺寸、三视图或尺寸标注的页），"
        "只根据那一页识别零件，忽略纯文字页（标题、参数表、公司信息等）。\n"
        "然后分析该零件图纸，把零件完整地分解成\"积木清单\"。\n"
        "积木类型：box 方块(dim=[长X,宽Y,高Z])；cylinder 圆柱(dim=[直径,高])；cone 圆台(dim=[底径,顶径,高]，顶径=0是圆锥)；extrude 拉伸体(任意2D多边形轮廓，points=[[x,y],...] 加 dim=[高])；revolve 旋转体(points=[[r,z],...] 半截面绕Z轴旋转)；loft 放样(points=截面1、points2=截面2)；sweep 扫掠(points=截面轮廓，path=空间路径)；spring 螺旋弹簧(dim=[线径,中径,圈数,螺距])。\n"
        "操作：add 加积木；cut 减积木(挖孔/槽)；intersect 求交。\n"
        "只输出一个 JSON 对象，格式：\n"
        "{\n"
        "  \"type\": \"part\",\n"
        "  \"ops\": [\n"
        "    {\"op\": \"add\", \"shape\": \"box\", \"dim\": [10.16, 2.5, 2.5], \"pos\": [0, 0, 0], \"fillet\": 0.4},\n"
        "    {\"op\": \"add\", \"shape\": \"box\", \"dim\": [0.64, 0.64, 11.5], \"pos\": [0.95, 0.93, -3.0], \"chamfer\": 0.2, \"array\": [4, 2.54, 0, 0]}\n"
        "  ],\n"
        "  \"fillet\": 0,\n"
        "  \"chamfer\": 0\n"
        "}\n"
        "规则：\n"
        "1. 第一个 op 是 add，是零件主体，放 pos [0,0,0]。\n"
        "2. pos：box 是左下角，cylinder 是底面圆心。\n"
        "3. 通孔用 cut cylinder，直径=孔径，高=板厚+2，z 取 -1。\n"
        "4. 等间距重复特征用 array=[数量,X间距,Y间距,Z间距]；圆周均布用 circ_array=[数量,总角度度]；对称件用 mirror=\"x\"/\"y\"/\"z\"。\n"
        "5. 尺寸优先读图纸标注(mm)，未标注按比例合理估计。\n"
        "6. 每个 op 可选 fillet(棱边圆角)和 chamfer(两端倒角)。\n"
        "7. 重要——完整还原细节：图纸未标注但实际常有的细节(棱边圆角、端部倒角、台阶、凸台等)按机械常识补上合理尺寸。\n"
        "8. 顶级 fillet/chamfer(外轮廓圆角/倒角)、shell(抽壳壁厚)、offset(整体偏移)、draft(拔模角)，没有填 0。";

    const std::string prompt = custom_prompt.empty() ? builtin_prompt : custom_prompt;
    std::string content;
    if (!call_vision(image_paths, prompt, api_key, model, base_url, &content, err))
        return false;
    try {
        *out = Part::from_json(nlohmann::json::parse(extract_json(content)));
        return true;
    } catch (const std::exception& e) {
        if (err) *err = std::string("failed to parse model output: ") + e.what() + "\n" + content;
        return false;
    }
}

bool geometry_to_part(const std::string& geometry_text,
                      const std::string& api_key,
                      const std::string& model,
                      const std::string& base_url,
                      Part* out,
                      const std::string& custom_prompt,
                      std::string* err) {
    const std::string builtin_prompt =
        "这是二维图纸的几何实体数据（可能包含三视图：俯视图/正视图/侧视图）。\n"
        "请先剔除干扰元素：尺寸标注线、中心线、剖面线、标题栏线、文字标注等，只保留零件的实际轮廓和特征（外轮廓、孔、槽、柱）。\n"
        "然后（若是三视图）综合三个视图理解零件的三维结构，把零件分解成\"积木清单\"。\n"
        "积木类型：box 方块(dim=[长X,宽Y,高Z])；cylinder 圆柱(dim=[直径,高])；cone 圆台(dim=[底径,顶径,高]，顶径=0是圆锥)；extrude 拉伸体(points=轮廓 + dim=[高])；revolve 旋转体(points=[r,z] 半截面绕Z轴)；loft 放样(points=截面1、points2=截面2)；sweep 扫掠(points=截面 + path=路径)；spring 螺旋弹簧(dim=[线径,中径,圈数,螺距])。\n"
        "操作：add 加积木(基体/凸台)；cut 减积木(挖孔/槽)；intersect 求交。\n"
        "只输出一个 JSON 对象，格式：\n"
        "{\"type\":\"part\",\"ops\":[{\"op\":\"add\",\"shape\":\"box\",\"dim\":[10.16,2.5,2.5],\"pos\":[0,0,0],\"fillet\":0.4}],\"fillet\":0,\"chamfer\":0}\n"
        "规则：\n"
        "1. 第一个 op 是 add，是零件主体，放 pos [0,0,0]。\n"
        "2. 尺寸直接用几何数据里的精确坐标计算（比如矩形轮廓 = 两条 LINE 的坐标差）。\n"
        "3. 通孔用 cut cylinder，直径=孔径，高=板厚+2，z 取 -1。\n"
        "4. 等间距重复特征用 array=[数量,X间距,Y间距,Z间距]；圆周均布用 circ_array=[数量,总角度度]；对称件用 mirror。\n"
        "5. 三视图的高度信息从正视图/侧视图读（俯视图只给长宽）。\n"
        "6. 圆角/倒角等细节若几何数据里有圆弧(ARC)或标注，则识别出来；否则按常识补。\n"
        "7. 顶级 fillet/chamfer/shell/offset/draft 没有填 0。";

    const std::string prompt = custom_prompt.empty() ? builtin_prompt : custom_prompt;
    const std::string full_prompt = prompt + "\n\n" + geometry_text;

    std::string content;
    if (!call_llm_text(full_prompt, api_key, model, base_url, &content, err))
        return false;
    try {
        *out = Part::from_json(nlohmann::json::parse(extract_json(content)));
        return true;
    } catch (const std::exception& e) {
        if (err) *err = std::string("failed to parse model output: ") + e.what() + "\n" + content;
        return false;
    }
}

}  // namespace free3d
