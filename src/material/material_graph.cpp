#include "material/material_graph.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <queue>
#include <set>
#include <utility>

#include <nlohmann/json.hpp>

namespace intro {
namespace material {
namespace {

using json = nlohmann::json;

int FiniteInt(float value, int fallback = 0) {
    if (!std::isfinite(value)) {
        return fallback;
    }
    return static_cast<int>(std::lround(value));
}

float ClampFloat(float value, float low, float high) {
    if (!std::isfinite(value)) {
        return low;
    }
    return std::clamp(value, low, high);
}

std::vector<NodeDesc> BuildNodeInfos() {
    std::vector<NodeDesc> infos(static_cast<size_t>(NodeType::Count));
    auto setColor = [](NodeDesc& d, uint32_t rgb) { d.header = Hex(rgb); };

    // ------------------------------------------------------------------ Input
    {
        NodeDesc& d = infos[static_cast<size_t>(NodeType::TexCoord)];
        d.type = NodeType::TexCoord;
        d.title = "纹理坐标";
        d.subtitle = "Texture Coordinate";
        d.category = "输入";
        setColor(d, 0x9C405F);
        d.outputCount = 1;
        d.outputs[0] = {"UV", PinKind::Vector, -1};
    }
    {
        NodeDesc& d = infos[static_cast<size_t>(NodeType::Mapping)];
        d.type = NodeType::Mapping;
        d.title = "映射";
        d.subtitle = "Mapping";
        d.category = "矢量";
        setColor(d, 0x6B4DA3);
        d.inputCount = 1;
        d.inputs[0] = {"向量", PinKind::Vector, -1};
        d.outputCount = 1;
        d.outputs[0] = {"向量", PinKind::Vector, -1};
        d.params = {
            {"旋转", ParamKind::Float, kSlotInput0, -3600.0f, 3600.0f, -1, EnumKind::None},
            {"缩放 U", ParamKind::Float, kSlotInput1, 0.01f, 64.0f, -1, EnumKind::None},
            {"缩放 V", ParamKind::Float, kSlotInput2, 0.01f, 64.0f, -1, EnumKind::None},
            {"偏移 U", ParamKind::Float, kSlotInput3, -64.0f, 64.0f, -1, EnumKind::None},
            {"偏移 V", ParamKind::Float, kSlotInput4, -64.0f, 64.0f, -1, EnumKind::None},
        };
    }
    // --------------------------------------------------------------- Textures
    {
        NodeDesc& d = infos[static_cast<size_t>(NodeType::Noise)];
        d.type = NodeType::Noise;
        d.title = "噪波纹理";
        d.subtitle = "Noise Texture";
        d.category = "纹理";
        setColor(d, 0xBC7034);
        d.inputCount = 5;
        d.inputs[0] = {"向量", PinKind::Vector, -1};
        d.inputs[1] = {"缩放", PinKind::Float, kSlotInput0};
        d.inputs[2] = {"细节", PinKind::Float, kSlotInput1};
        d.inputs[3] = {"粗糙度", PinKind::Float, kSlotInput2};
        d.inputs[4] = {"扭曲", PinKind::Float, kSlotInput3};
        d.outputCount = 2;
        d.outputs[0] = {"系数", PinKind::Float, -1};
        d.outputs[1] = {"颜色", PinKind::Color, -1};
        d.params = {
            {"缩放", ParamKind::Float, kSlotInput0, 0.1f, 64.0f, 1, EnumKind::None},
            {"细节", ParamKind::Float, kSlotInput1, 0.0f, 8.0f, 2, EnumKind::None},
            {"粗糙度", ParamKind::Float, kSlotInput2, 0.0f, 1.0f, 3, EnumKind::None},
            {"扭曲", ParamKind::Float, kSlotInput3, 0.0f, 4.0f, 4, EnumKind::None},
        };
    }
    {
        NodeDesc& d = infos[static_cast<size_t>(NodeType::Voronoi)];
        d.type = NodeType::Voronoi;
        d.title = "沃罗诺伊";
        d.subtitle = "Voronoi Texture";
        d.category = "纹理";
        setColor(d, 0xB46B33);
        d.inputCount = 3;
        d.inputs[0] = {"向量", PinKind::Vector, -1};
        d.inputs[1] = {"缩放", PinKind::Float, kSlotInput0};
        d.inputs[2] = {"随机", PinKind::Float, kSlotInput1};
        d.outputCount = 2;
        d.outputs[0] = {"距离", PinKind::Float, -1};
        d.outputs[1] = {"单元颜色", PinKind::Color, -1};
        d.params = {
            {"缩放", ParamKind::Float, kSlotInput0, 0.1f, 64.0f, 1, EnumKind::None},
            {"随机", ParamKind::Float, kSlotInput1, 0.0f, 1.0f, 2, EnumKind::None},
        };
    }
    {
        NodeDesc& d = infos[static_cast<size_t>(NodeType::Wave)];
        d.type = NodeType::Wave;
        d.title = "波纹纹理";
        d.subtitle = "Wave Texture";
        d.category = "纹理";
        setColor(d, 0xB26D38);
        d.inputCount = 4;
        d.inputs[0] = {"向量", PinKind::Vector, -1};
        d.inputs[1] = {"缩放", PinKind::Float, kSlotInput0};
        d.inputs[2] = {"扭曲", PinKind::Float, kSlotInput1};
        d.inputs[3] = {"细节", PinKind::Float, kSlotInput2};
        d.outputCount = 2;
        d.outputs[0] = {"系数", PinKind::Float, -1};
        d.outputs[1] = {"颜色", PinKind::Color, -1};
        d.params = {
            {"类型", ParamKind::Enum, kSlotMode, 0.0f, 1.0f, -1, EnumKind::WaveType},
            {"缩放", ParamKind::Float, kSlotInput0, 0.1f, 64.0f, 1, EnumKind::None},
            {"扭曲", ParamKind::Float, kSlotInput1, 0.0f, 8.0f, 2, EnumKind::None},
            {"细节", ParamKind::Float, kSlotInput2, 0.0f, 8.0f, 3, EnumKind::None},
        };
    }
    {
        NodeDesc& d = infos[static_cast<size_t>(NodeType::Checker)];
        d.type = NodeType::Checker;
        d.title = "棋盘格";
        d.subtitle = "Checker Texture";
        d.category = "纹理";
        setColor(d, 0xB2773B);
        d.inputCount = 4;
        d.inputs[0] = {"向量", PinKind::Vector, -1};
        d.inputs[1] = {"缩放", PinKind::Float, kSlotInput0};
        d.inputs[2] = {"颜色 1", PinKind::Color, kSlotColorA};
        d.inputs[3] = {"颜色 2", PinKind::Color, kSlotColorB};
        d.outputCount = 2;
        d.outputs[0] = {"颜色", PinKind::Color, -1};
        d.outputs[1] = {"系数", PinKind::Float, -1};
        d.params = {
            {"缩放", ParamKind::Float, kSlotInput0, 0.1f, 64.0f, 1, EnumKind::None},
            {"颜色 1", ParamKind::Color, kSlotColorA, 0.0f, 1.0f, 2, EnumKind::None},
            {"颜色 2", ParamKind::Color, kSlotColorB, 0.0f, 1.0f, 3, EnumKind::None},
        };
    }
    {
        NodeDesc& d = infos[static_cast<size_t>(NodeType::Image)];
        d.type = NodeType::Image;
        d.title = "图片纹理";
        d.subtitle = "Image Texture";
        d.category = "纹理";
        setColor(d, 0xB85C46);
        d.inputCount = 1;
        d.inputs[0] = {"向量", PinKind::Vector, -1};
        d.outputCount = 6;
        d.outputs[0] = {"颜色", PinKind::Color, -1};
        d.outputs[1] = {"系数", PinKind::Float, -1};
        d.outputs[2] = {"R", PinKind::Float, -1};
        d.outputs[3] = {"G", PinKind::Float, -1};
        d.outputs[4] = {"B", PinKind::Float, -1};
        d.outputs[5] = {"Alpha", PinKind::Float, -1};
        d.params = {
            {"图片", ParamKind::Image, -1, 0.0f, 0.0f, -1, EnumKind::None},
            {"插值", ParamKind::Enum, kSlotImageInterpolation, 0.0f, 2.0f, -1,
             EnumKind::ImageInterpolation},
            {"平铺", ParamKind::Enum, kSlotMode, 0.0f, 3.0f, -1, EnumKind::ImageExtension},
        };
    }
    // -------------------------------------------------------------- Converters
    {
        NodeDesc& d = infos[static_cast<size_t>(NodeType::ColorRamp)];
        d.type = NodeType::ColorRamp;
        d.title = "颜色渐变";
        d.subtitle = "Color Ramp";
        d.category = "转换";
        setColor(d, 0x7B4CB3);
        d.inputCount = 1;
        d.inputs[0] = {"系数", PinKind::Float, kSlotInput0};
        d.outputCount = 1;
        d.outputs[0] = {"颜色", PinKind::Color, -1};
        d.params = {
            {"插值", ParamKind::Enum, kSlotRampMode, 0.0f, 2.0f, -1,
             EnumKind::RampInterpolation},
            {"色带", ParamKind::Ramp, kSlotRampColor0, 0.0f, 1.0f, -1, EnumKind::None},
        };
    }
    {
        NodeDesc& d = infos[static_cast<size_t>(NodeType::MixColor)];
        d.type = NodeType::MixColor;
        d.title = "混合颜色";
        d.subtitle = "Mix Color";
        d.category = "颜色";
        setColor(d, 0x894FB8);
        d.inputCount = 3;
        d.inputs[0] = {"系数", PinKind::Float, kSlotInput0};
        d.inputs[1] = {"A", PinKind::Color, kSlotColorA};
        d.inputs[2] = {"B", PinKind::Color, kSlotColorB};
        d.outputCount = 1;
        d.outputs[0] = {"颜色", PinKind::Color, -1};
        d.params = {
            {"模式", ParamKind::Enum, kSlotMode, 0.0f, 4.0f, -1, EnumKind::BlendMode},
            {"系数", ParamKind::Float, kSlotInput0, 0.0f, 1.0f, 0, EnumKind::None},
            {"颜色 A", ParamKind::Color, kSlotColorA, 0.0f, 1.0f, 1, EnumKind::None},
            {"颜色 B", ParamKind::Color, kSlotColorB, 0.0f, 1.0f, 2, EnumKind::None},
        };
    }
    {
        NodeDesc& d = infos[static_cast<size_t>(NodeType::Math)];
        d.type = NodeType::Math;
        d.title = "运算";
        d.subtitle = "Math";
        d.category = "转换";
        setColor(d, 0x565AB5);
        d.inputCount = 2;
        d.inputs[0] = {"A", PinKind::Float, kSlotInput0};
        d.inputs[1] = {"B", PinKind::Float, kSlotInput1};
        d.outputCount = 1;
        d.outputs[0] = {"值", PinKind::Float, -1};
        d.params = {
            {"运算", ParamKind::Enum, kSlotMode, 0.0f, 9.0f, -1, EnumKind::MathOperation},
            {"A", ParamKind::Float, kSlotInput0, -100.0f, 100.0f, 0, EnumKind::None},
            {"B", ParamKind::Float, kSlotInput1, -100.0f, 100.0f, 1, EnumKind::None},
        };
    }
    {
        NodeDesc& d = infos[static_cast<size_t>(NodeType::Bump)];
        d.type = NodeType::Bump;
        d.title = "凹凸";
        d.subtitle = "Bump";
        d.category = "矢量";
        setColor(d, 0x5359AB);
        d.inputCount = 3;
        d.inputs[0] = {"高度", PinKind::Float, kSlotInput0};
        d.inputs[1] = {"强度", PinKind::Float, kSlotInput1};
        d.inputs[2] = {"距离", PinKind::Float, kSlotInput2};
        d.outputCount = 1;
        d.outputs[0] = {"法线", PinKind::Vector, -1};
        d.params = {
            {"高度", ParamKind::Float, kSlotInput0, 0.0f, 1.0f, 0, EnumKind::None},
            {"强度", ParamKind::Float, kSlotInput1, 0.0f, 2.0f, 1, EnumKind::None},
            {"距离", ParamKind::Float, kSlotInput2, 0.0f, 1.0f, 2, EnumKind::None},
        };
    }
    // ---------------------------------------------------------------- Shaders
    {
        NodeDesc& d = infos[static_cast<size_t>(NodeType::Principled)];
        d.type = NodeType::Principled;
        d.title = "原理化 BSDF";
        d.subtitle = "Principled BSDF";
        d.category = "着色器";
        setColor(d, 0x16866A);
        d.inputCount = 6;
        d.inputs[0] = {"基础色", PinKind::Color, kSlotColorA};
        d.inputs[1] = {"金属度", PinKind::Float, kSlotInput0};
        d.inputs[2] = {"粗糙度", PinKind::Float, kSlotInput1};
        d.inputs[3] = {"自发光", PinKind::Color, kSlotColorB};
        d.inputs[4] = {"发光强度", PinKind::Float, kSlotInput2};
        d.inputs[5] = {"法线", PinKind::Vector, -1};
        d.outputCount = 1;
        d.outputs[0] = {"BSDF", PinKind::Shader, -1};
        d.params = {
            {"基础色", ParamKind::Color, kSlotColorA, 0.0f, 1.0f, 0, EnumKind::None},
            {"金属度", ParamKind::Float, kSlotInput0, 0.0f, 1.0f, 1, EnumKind::None},
            {"粗糙度", ParamKind::Float, kSlotInput1, 0.0f, 1.0f, 2, EnumKind::None},
            {"自发光", ParamKind::Color, kSlotColorB, 0.0f, 1.0f, 3, EnumKind::None},
            {"发光强度", ParamKind::Float, kSlotInput2, 0.0f, 20.0f, 4, EnumKind::None},
        };
    }
    {
        NodeDesc& d = infos[static_cast<size_t>(NodeType::Output)];
        d.type = NodeType::Output;
        d.title = "材质输出";
        d.subtitle = "Material Output";
        d.category = "输出";
        setColor(d, 0x9E4150);
        d.inputCount = 2;
        d.inputs[0] = {"表面", PinKind::Shader, -1};
        d.inputs[1] = {"高度", PinKind::Float, kSlotInput0};
        d.outputCount = 0;
        d.params = {
            {"高度", ParamKind::Float, kSlotInput0, 0.0f, 1.0f, 1, EnumKind::None},
        };
    }
    return infos;
}

const std::vector<const char*>& OptionsFor(EnumKind kind) {
    static const std::vector<const char*> empty;
    static const std::vector<const char*> ramp = {"线性", "缓动", "阶梯"};
    static const std::vector<const char*> blend = {"混合", "相乘", "相加", "滤色", "叠加"};
    static const std::vector<const char*> math = {"相加", "相减", "相乘", "相除", "乘方",
                                                 "最小值", "最大值", "正弦", "余弦", "绝对值"};
    static const std::vector<const char*> wave = {"带状", "环形"};
    static const std::vector<const char*> imageExtension = {"重复", "扩展", "裁剪", "镜像"};
    static const std::vector<const char*> imageInterpolation = {"线性", "三次型", "最近"};
    switch (kind) {
    case EnumKind::RampInterpolation:
        return ramp;
    case EnumKind::BlendMode:
        return blend;
    case EnumKind::MathOperation:
        return math;
    case EnumKind::WaveType:
        return wave;
    case EnumKind::ImageExtension:
        return imageExtension;
    case EnumKind::ImageInterpolation:
        return imageInterpolation;
    case EnumKind::None:
    default:
        return empty;
    }
}

void SetColorParam(std::array<float, kParamCount>& params, int slot, float r, float g, float b) {
    params[static_cast<size_t>(slot)] = r;
    params[static_cast<size_t>(slot + 1)] = g;
    params[static_cast<size_t>(slot + 2)] = b;
}

bool Reaches(const Graph& graph, int startId, int targetId) {
    std::set<int> visited;
    std::vector<int> stack{startId};
    while (!stack.empty()) {
        const int current = stack.back();
        stack.pop_back();
        if (current == targetId) {
            return true;
        }
        if (!visited.insert(current).second) {
            continue;
        }
        for (const GraphLink& link : graph.links) {
            if (link.fromNode == current) {
                stack.push_back(link.toNode);
            }
        }
    }
    return false;
}

} // namespace

const NodeDesc& NodeInfo(NodeType type) {
    static const std::vector<NodeDesc> infos = BuildNodeInfos();
    const int index = static_cast<int>(type);
    if (index < 0 || index >= static_cast<int>(infos.size())) {
        return infos[0];
    }
    return infos[static_cast<size_t>(index)];
}

const std::vector<const char*>& EnumOptions(EnumKind kind) { return OptionsFor(kind); }

int EnumOptionCount(EnumKind kind) {
    return static_cast<int>(OptionsFor(kind).size());
}

const char* EnumLabel(EnumKind kind, int index) {
    const auto& options = OptionsFor(kind);
    if (index < 0 || index >= static_cast<int>(options.size())) {
        return "";
    }
    return options[static_cast<size_t>(index)];
}

int ParamColorSlot(const GraphNode& node, int slot) {
    (void)node;
    return slot;
}

std::array<float, kParamCount> DefaultNodeParams(NodeType type) {
    std::array<float, kParamCount> params{};
    params.fill(0.0f);
    switch (type) {
    case NodeType::Mapping:
        params[kSlotInput1] = 1.0f;
        params[kSlotInput2] = 1.0f;
        break;
    case NodeType::Noise:
        params[kSlotInput0] = 2.35f;
        params[kSlotInput1] = 3.6f;
        params[kSlotInput2] = 0.55f;
        params[kSlotInput3] = 0.28f;
        break;
    case NodeType::Voronoi:
        params[kSlotInput0] = 8.0f;
        params[kSlotInput1] = 0.9f;
        break;
    case NodeType::Wave:
        params[kSlotMode] = 0.0f;
        params[kSlotInput0] = 4.0f;
        params[kSlotInput1] = 1.2f;
        params[kSlotInput2] = 2.0f;
        break;
    case NodeType::Checker:
        params[kSlotInput0] = 8.0f;
        SetColorParam(params, kSlotColorA, 0.055f, 0.075f, 0.105f);
        SetColorParam(params, kSlotColorB, 0.82f, 0.76f, 0.66f);
        break;
    case NodeType::ColorRamp:
        params[kSlotInput0] = 0.5f;
        params[kSlotRampMode] = 0.0f;
        params[kSlotRampStops] = 4.0f;
        params[kSlotRampPosition0 + 0] = 0.30f;
        params[kSlotRampPosition0 + 1] = 0.43f;
        params[kSlotRampPosition0 + 2] = 0.56f;
        params[kSlotRampPosition0 + 3] = 0.71f;
        SetColorParam(params, kSlotRampColor0 + 0, 0.035f, 0.180f, 0.205f);
        SetColorParam(params, kSlotRampColor0 + 3, 0.060f, 0.390f, 0.380f);
        SetColorParam(params, kSlotRampColor0 + 6, 0.720f, 0.315f, 0.125f);
        SetColorParam(params, kSlotRampColor0 + 9, 0.980f, 0.690f, 0.370f);
        break;
    case NodeType::MixColor:
        params[kSlotInput0] = 0.5f;
        params[kSlotMode] = 0.0f;
        SetColorParam(params, kSlotColorA, 0.80f, 0.30f, 0.13f);
        SetColorParam(params, kSlotColorB, 0.06f, 0.34f, 0.37f);
        break;
    case NodeType::Image:
        params[kSlotMode] = 0.0f;
        params[kSlotImageInterpolation] = 0.0f;
        break;
    case NodeType::Math:
        params[kSlotMode] = 0.0f;
        params[kSlotInput0] = 0.5f;
        params[kSlotInput1] = 0.5f;
        break;
    case NodeType::Bump:
        params[kSlotInput0] = 0.5f;
        params[kSlotInput1] = 0.42f;
        params[kSlotInput2] = 0.055f;
        break;
    case NodeType::Principled:
        SetColorParam(params, kSlotColorA, 0.78f, 0.37f, 0.16f);
        params[kSlotInput0] = 0.44f;
        params[kSlotInput1] = 0.36f;
        SetColorParam(params, kSlotColorB, 0.0f, 0.0f, 0.0f);
        params[kSlotInput2] = 0.0f;
        break;
    case NodeType::Output:
        params[kSlotInput0] = 0.5f;
        break;
    case NodeType::TexCoord:
    default:
        break;
    }
    return params;
}

Graph MakeDefaultGraph() {
    Graph graph;
    const int tex = AddNode(graph, NodeType::TexCoord, 24.0f, 182.0f);
    const int noise = AddNode(graph, NodeType::Noise, 246.0f, 54.0f);
    const int ramp = AddNode(graph, NodeType::ColorRamp, 468.0f, 48.0f);
    const int bump = AddNode(graph, NodeType::Bump, 468.0f, 248.0f);
    const int principled = AddNode(graph, NodeType::Principled, 690.0f, 150.0f);
    const int output = AddNode(graph, NodeType::Output, 912.0f, 262.0f);
    if (GraphNode* n = FindNode(graph, noise)) {
        n->params[kSlotInput0] = 2.35f;
        n->params[kSlotInput1] = 3.6f;
        n->params[kSlotInput2] = 0.55f;
        n->params[kSlotInput3] = 0.28f;
    }
    if (GraphNode* n = FindNode(graph, ramp)) {
        n->params[kSlotRampStops] = 4.0f;
        n->params[kSlotRampPosition0] = 0.30f;
        n->params[kSlotRampPosition0 + 1] = 0.43f;
        n->params[kSlotRampPosition0 + 2] = 0.56f;
        n->params[kSlotRampPosition0 + 3] = 0.71f;
        SetColorParam(n->params, kSlotRampColor0, 0.035f, 0.180f, 0.205f);
        SetColorParam(n->params, kSlotRampColor0 + 3, 0.060f, 0.390f, 0.380f);
        SetColorParam(n->params, kSlotRampColor0 + 6, 0.720f, 0.315f, 0.125f);
        SetColorParam(n->params, kSlotRampColor0 + 9, 0.980f, 0.690f, 0.370f);
    }
    if (GraphNode* n = FindNode(graph, bump)) {
        n->params[kSlotInput1] = 0.42f;
        n->params[kSlotInput2] = 0.055f;
    }
    if (GraphNode* n = FindNode(graph, principled)) {
        n->params[kSlotInput0] = 0.44f;
        n->params[kSlotInput1] = 0.36f;
    }
    Connect(graph, tex, 0, noise, 0);
    Connect(graph, noise, 0, ramp, 0);
    Connect(graph, ramp, 0, principled, 0);
    Connect(graph, noise, 0, bump, 0);
    Connect(graph, bump, 0, principled, 5);
    Connect(graph, principled, 0, output, 0);
    return graph;
}

GraphNode* FindNode(Graph& graph, int id) {
    for (GraphNode& node : graph.nodes) {
        if (node.id == id) {
            return &node;
        }
    }
    return nullptr;
}

const GraphNode* FindNode(const Graph& graph, int id) {
    for (const GraphNode& node : graph.nodes) {
        if (node.id == id) {
            return &node;
        }
    }
    return nullptr;
}

int FindNodeIndex(const Graph& graph, int id) {
    for (size_t i = 0; i < graph.nodes.size(); ++i) {
        if (graph.nodes[i].id == id) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

int AddNode(Graph& graph, NodeType type, float x, float y) {
    if (static_cast<int>(type) < 0 || type == NodeType::Count ||
        static_cast<int>(graph.nodes.size()) >= kMaxNodes) {
        return -1;
    }
    if (type == NodeType::Output) {
        for (const GraphNode& node : graph.nodes) {
            if (node.type == NodeType::Output) {
                return -1;
            }
        }
    }
    GraphNode node;
    node.id = graph.nextId++;
    node.type = type;
    node.x = std::clamp(x, -5000.0f, 5000.0f);
    node.y = std::clamp(y, -5000.0f, 5000.0f);
    node.params = DefaultNodeParams(type);
    graph.nodes.push_back(node);
    return node.id;
}

bool DeleteNode(Graph& graph, int id) {
    const int index = FindNodeIndex(graph, id);
    if (index < 0 || graph.nodes[static_cast<size_t>(index)].type == NodeType::Output) {
        return false;
    }
    graph.nodes.erase(graph.nodes.begin() + index);
    graph.links.erase(std::remove_if(graph.links.begin(), graph.links.end(),
                                     [id](const GraphLink& link) {
                                         return link.fromNode == id || link.toNode == id;
                                     }),
                      graph.links.end());
    return true;
}

int DuplicateNode(Graph& graph, int id, float offset) {
    const GraphNode* source = FindNode(graph, id);
    if (!source || static_cast<int>(graph.nodes.size()) >= kMaxNodes) {
        return -1;
    }
    GraphNode copy = *source;
    copy.id = graph.nextId++;
    copy.x += offset;
    copy.y += offset;
    graph.nodes.push_back(copy);
    return copy.id;
}

bool PinKindCompatible(PinKind from, PinKind to) { return from == to; }

bool CanConnect(const Graph& graph, int fromNode, int fromPin, int toNode, int toPin,
                std::string* reason) {
    auto fail = [reason](const char* text) {
        if (reason) {
            *reason = text;
        }
        return false;
    };
    const GraphNode* from = FindNode(graph, fromNode);
    const GraphNode* to = FindNode(graph, toNode);
    if (!from || !to) {
        return fail("节点不存在");
    }
    const NodeDesc& fromInfo = NodeInfo(from->type);
    const NodeDesc& toInfo = NodeInfo(to->type);
    if (fromPin < 0 || fromPin >= fromInfo.outputCount || toPin < 0 ||
        toPin >= toInfo.inputCount) {
        return fail("端口不存在");
    }
    if (!PinKindCompatible(fromInfo.outputs[fromPin].kind, toInfo.inputs[toPin].kind)) {
        return fail("端口类型不匹配");
    }
    if (fromNode == toNode) {
        return fail("不能连接到节点自身");
    }
    for (const GraphLink& link : graph.links) {
        if (link.fromNode == fromNode && link.fromPin == fromPin &&
            link.toNode == toNode && link.toPin == toPin) {
            return fail("连接已存在");
        }
    }
    // Adding from -> to creates a cycle exactly when `to` can already reach `from`.
    if (Reaches(graph, toNode, fromNode)) {
        return fail("不能创建循环连接");
    }
    if (static_cast<int>(graph.links.size()) >= kMaxLinks) {
        // Replacing an existing link does not grow the graph.
        const int existing = LinkAtInput(graph, toNode, toPin);
        if (existing < 0) {
            return fail("连接数量已达上限");
        }
    }
    if (reason) {
        reason->clear();
    }
    return true;
}

bool Connect(Graph& graph, int fromNode, int fromPin, int toNode, int toPin) {
    if (!CanConnect(graph, fromNode, fromPin, toNode, toPin)) {
        return false;
    }
    const int existing = LinkAtInput(graph, toNode, toPin);
    if (existing >= 0) {
        graph.links.erase(graph.links.begin() + existing);
    }
    graph.links.push_back({fromNode, fromPin, toNode, toPin});
    return true;
}

bool RemoveLink(Graph& graph, int linkIndex) {
    if (linkIndex < 0 || linkIndex >= static_cast<int>(graph.links.size())) {
        return false;
    }
    graph.links.erase(graph.links.begin() + linkIndex);
    return true;
}

bool RemoveLinkAtInput(Graph& graph, int toNode, int toPin) {
    const int index = LinkAtInput(graph, toNode, toPin);
    return index >= 0 && RemoveLink(graph, index);
}

int LinkAtInput(const Graph& graph, int toNode, int toPin) {
    for (size_t i = 0; i < graph.links.size(); ++i) {
        if (graph.links[i].toNode == toNode && graph.links[i].toPin == toPin) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool IsInputConnected(const Graph& graph, int nodeId, int pin) {
    return LinkAtInput(graph, nodeId, pin) >= 0;
}

void DisconnectInput(Graph& graph, int nodeId, int pin) {
    (void)RemoveLinkAtInput(graph, nodeId, pin);
}

void PruneUnusedNodes(Graph& graph) {
    std::set<int> reachable;
    std::vector<int> stack;
    for (const GraphNode& node : graph.nodes) {
        if (node.type == NodeType::Output) {
            stack.push_back(node.id);
        }
    }
    while (!stack.empty()) {
        const int current = stack.back();
        stack.pop_back();
        if (!reachable.insert(current).second) {
            continue;
        }
        for (const GraphLink& link : graph.links) {
            if (link.toNode == current) {
                stack.push_back(link.fromNode);
            }
        }
    }
    graph.nodes.erase(std::remove_if(graph.nodes.begin(), graph.nodes.end(),
                                     [&reachable](const GraphNode& node) {
                                         return reachable.count(node.id) == 0;
                                     }),
                      graph.nodes.end());
    graph.links.erase(std::remove_if(graph.links.begin(), graph.links.end(),
                                     [&reachable](const GraphLink& link) {
                                         return reachable.count(link.fromNode) == 0 ||
                                                reachable.count(link.toNode) == 0;
                                     }),
                      graph.links.end());
}

void RampSanitize(GraphNode& node) {
    auto& p = node.params;
    p[kSlotRampMode] = static_cast<float>(
        std::clamp(FiniteInt(p[kSlotRampMode], 0), 0, EnumOptionCount(EnumKind::RampInterpolation) - 1));
    int stops = std::clamp(FiniteInt(p[kSlotRampStops], 4), 2, 4);
    p[kSlotRampStops] = static_cast<float>(stops);
    for (int i = 0; i < stops; ++i) {
        float low = i == 0 ? 0.0f : p[kSlotRampPosition0 + i - 1] + 0.02f;
        float high = i == stops - 1 ? 1.0f : 1.0f - 0.02f * static_cast<float>(stops - 1 - i);
        float position = ClampFloat(p[kSlotRampPosition0 + i], low, high);
        p[kSlotRampPosition0 + i] = position;
        for (int c = 0; c < 3; ++c) {
            p[kSlotRampColor0 + i * 3 + c] = ClampFloat(p[kSlotRampColor0 + i * 3 + c], 0.0f, 1.0f);
        }
    }
    for (int i = stops; i < 4; ++i) {
        p[kSlotRampPosition0 + i] = ClampFloat(p[kSlotRampPosition0 + i], 0.0f, 1.0f);
        for (int c = 0; c < 3; ++c) {
            p[kSlotRampColor0 + i * 3 + c] = ClampFloat(p[kSlotRampColor0 + i * 3 + c], 0.0f, 1.0f);
        }
    }
    p[kSlotInput0] = ClampFloat(p[kSlotInput0], 0.0f, 1.0f);
}

Vec3 RampSample(const GraphNode& node, float factor) {
    auto& p = node.params;
    const int stops = std::clamp(FiniteInt(p[kSlotRampStops], 4), 2, 4);
    auto colorAt = [&p](int i) -> Vec3 {
        return {p[kSlotRampColor0 + i * 3], p[kSlotRampColor0 + i * 3 + 1],
                p[kSlotRampColor0 + i * 3 + 2]};
    };
    auto mix = [](const Vec3& a, const Vec3& b, float t) -> Vec3 {
        return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
    };
    const float f = Clamp01(factor);
    if (f <= p[kSlotRampPosition0]) {
        return colorAt(0);
    }
    if (f >= p[kSlotRampPosition0 + stops - 1]) {
        return colorAt(stops - 1);
    }
    for (int i = 1; i < stops; ++i) {
        const float left = p[kSlotRampPosition0 + i - 1];
        const float right = p[kSlotRampPosition0 + i];
        if (f < right) {
            float t = std::clamp((f - left) / std::max(right - left, 0.0001f), 0.0f, 1.0f);
            const int mode = FiniteInt(p[kSlotRampMode], 0);
            if (mode == 1) {
                t = t * t * (3.0f - 2.0f * t);
            } else if (mode == 2) {
                t = 0.0f;
            }
            return mix(colorAt(i - 1), colorAt(i), t);
        }
    }
    return colorAt(stops - 1);
}

bool RampAddStop(Graph& graph, int nodeId) {
    GraphNode* node = FindNode(graph, nodeId);
    if (!node || node->type != NodeType::ColorRamp) {
        return false;
    }
    auto& p = node->params;
    int stops = std::clamp(FiniteInt(p[kSlotRampStops], 4), 2, 4);
    if (stops >= 4) {
        return false;
    }
    int best = 0;
    float widest = -1.0f;
    for (int i = 0; i < stops - 1; ++i) {
        const float width = p[kSlotRampPosition0 + i + 1] - p[kSlotRampPosition0 + i];
        if (width > widest) {
            widest = width;
            best = i;
        }
    }
    for (int i = stops; i > best + 1; --i) {
        p[kSlotRampPosition0 + i] = p[kSlotRampPosition0 + i - 1];
        for (int c = 0; c < 3; ++c) {
            p[kSlotRampColor0 + i * 3 + c] = p[kSlotRampColor0 + (i - 1) * 3 + c];
        }
    }
    const int insert = best + 1;
    const float leftPos = p[kSlotRampPosition0 + best];
    const float rightPos = p[kSlotRampPosition0 + best + 1];
    p[kSlotRampPosition0 + insert] = 0.5f * (leftPos + rightPos);
    for (int c = 0; c < 3; ++c) {
        p[kSlotRampColor0 + insert * 3 + c] =
            0.5f * (p[kSlotRampColor0 + best * 3 + c] + p[kSlotRampColor0 + (best + 1) * 3 + c]);
    }
    p[kSlotRampStops] = static_cast<float>(stops + 1);
    // Note: after shifting, the right endpoint's position has moved by one
    // slot; recompute the midpoint from the actual post-shift neighbours.
    (void)rightPos;
    return true;
}

bool RampRemoveStop(Graph& graph, int nodeId, int stopIndex) {
    GraphNode* node = FindNode(graph, nodeId);
    if (!node || node->type != NodeType::ColorRamp) {
        return false;
    }
    auto& p = node->params;
    int stops = std::clamp(FiniteInt(p[kSlotRampStops], 4), 2, 4);
    if (stops <= 2 || stopIndex < 0 || stopIndex >= stops) {
        return false;
    }
    for (int i = stopIndex; i < stops - 1; ++i) {
        p[kSlotRampPosition0 + i] = p[kSlotRampPosition0 + i + 1];
        for (int c = 0; c < 3; ++c) {
            p[kSlotRampColor0 + i * 3 + c] = p[kSlotRampColor0 + (i + 1) * 3 + c];
        }
    }
    p[kSlotRampStops] = static_cast<float>(stops - 1);
    RampSanitize(*node);
    return true;
}

void RampMoveStop(GraphNode& node, int stopIndex, float position) {
    auto& p = node.params;
    const int stops = std::clamp(FiniteInt(p[kSlotRampStops], 4), 2, 4);
    if (stopIndex < 0 || stopIndex >= stops) {
        return;
    }
    const float low = stopIndex == 0 ? 0.0f : p[kSlotRampPosition0 + stopIndex - 1] + 0.02f;
    const float high = stopIndex == stops - 1 ? 1.0f : p[kSlotRampPosition0 + stopIndex + 1] - 0.02f;
    p[kSlotRampPosition0 + stopIndex] = std::clamp(position, low, std::max(low, high));
}

std::string SerializeGraph(const Graph& graph) {
    json doc;
    doc["version"] = 1;
    doc["nextId"] = graph.nextId;
    json nodes = json::array();
    for (const GraphNode& node : graph.nodes) {
        json entry;
        entry["id"] = node.id;
        entry["type"] = static_cast<int>(node.type);
        entry["x"] = node.x;
        entry["y"] = node.y;
        entry["params"] = node.params;
        if (!node.imagePath.empty()) {
            entry["image"] = node.imagePath;
        }
        nodes.push_back(std::move(entry));
    }
    json links = json::array();
    for (const GraphLink& link : graph.links) {
        links.push_back({{"fromNode", link.fromNode},
                         {"fromPin", link.fromPin},
                         {"toNode", link.toNode},
                         {"toPin", link.toPin}});
    }
    doc["nodes"] = std::move(nodes);
    doc["links"] = std::move(links);
    return doc.dump(2);
}

bool DeserializeGraph(const std::string& jsonText, Graph& outGraph) {
    json doc;
    try {
        doc = json::parse(jsonText);
    } catch (...) {
        return false;
    }
    if (!doc.is_object() || !doc.contains("nodes") || !doc["nodes"].is_array() ||
        !doc.contains("links") || !doc["links"].is_array()) {
        return false;
    }
    if (doc.value("version", 1) != 1) {
        return false;
    }
    const json& nodes = doc["nodes"];
    const json& links = doc["links"];
    if (nodes.empty() || nodes.size() > static_cast<size_t>(kMaxNodes) ||
        links.size() > static_cast<size_t>(kMaxLinks)) {
        return false;
    }
    Graph parsed;
    std::set<int> ids;
    int outputCount = 0;
    for (const json& entry : nodes) {
        if (!entry.is_object() || !entry.contains("id") || !entry["id"].is_number_integer() ||
            !entry.contains("type") || !entry["type"].is_number_integer()) {
            return false;
        }
        GraphNode node;
        node.id = entry["id"].get<int>();
        const int typeValue = entry["type"].get<int>();
        if (node.id <= 0 || node.id > 100000000 || !ids.insert(node.id).second ||
            typeValue < 0 || typeValue >= static_cast<int>(NodeType::Count)) {
            return false;
        }
        node.type = static_cast<NodeType>(typeValue);
        if (node.type == NodeType::Output) {
            ++outputCount;
        }
        node.x = std::clamp(entry.value("x", 0.0f), -5000.0f, 5000.0f);
        node.y = std::clamp(entry.value("y", 0.0f), -5000.0f, 5000.0f);
        if (!std::isfinite(node.x) || !std::isfinite(node.y)) {
            return false;
        }
        node.params = DefaultNodeParams(node.type);
        if (entry.contains("params")) {
            if (!entry["params"].is_array() || entry["params"].size() != kParamCount) {
                return false;
            }
            for (int i = 0; i < kParamCount; ++i) {
                if (!entry["params"][static_cast<size_t>(i)].is_number()) {
                    return false;
                }
                const float value = entry["params"][static_cast<size_t>(i)].get<float>();
                if (!std::isfinite(value)) {
                    return false;
                }
                node.params[static_cast<size_t>(i)] = value;
            }
        }
        const NodeDesc& info = NodeInfo(node.type);
        node.imagePath.clear();
        if (entry.contains("image")) {
            if (!entry["image"].is_string()) {
                return false;
            }
            if (node.type == NodeType::Image) {
                node.imagePath = entry["image"].get<std::string>();
                if (node.imagePath.size() > 1024) {
                    return false;
                }
            }
        }
        if (node.type == NodeType::ColorRamp) {
            RampSanitize(node);
        } else {
            for (const ParamDesc& desc : info.params) {
                if (desc.kind == ParamKind::Color) {
                    for (int c = 0; c < 3; ++c) {
                        node.params[static_cast<size_t>(desc.slot + c)] =
                            ClampFloat(node.params[static_cast<size_t>(desc.slot + c)], 0.0f, 1.0f);
                    }
                } else if (desc.kind == ParamKind::Float) {
                    node.params[static_cast<size_t>(desc.slot)] =
                        ClampFloat(node.params[static_cast<size_t>(desc.slot)], desc.minValue,
                                   desc.maxValue);
                } else if (desc.kind == ParamKind::Enum) {
                    const int count = EnumOptionCount(desc.enumKind);
                    node.params[static_cast<size_t>(desc.slot)] = static_cast<float>(
                        std::clamp(FiniteInt(node.params[static_cast<size_t>(desc.slot)], 0), 0,
                                   std::max(count - 1, 0)));
                }
            }
            if (node.type == NodeType::Bump || node.type == NodeType::Principled ||
                node.type == NodeType::MixColor || node.type == NodeType::Math ||
                node.type == NodeType::Noise) {
                // Pin defaults that are not exposed as inspector fields stay safe.
                for (int slot = 0; slot <= kSlotInput4; ++slot) {
                    node.params[static_cast<size_t>(slot)] =
                        ClampFloat(node.params[static_cast<size_t>(slot)], -1000.0f, 1000.0f);
                }
                if (node.type == NodeType::Principled) {
                    node.params[kSlotInput0] = ClampFloat(node.params[kSlotInput0], 0.0f, 1.0f);
                    node.params[kSlotInput1] = ClampFloat(node.params[kSlotInput1], 0.0f, 1.0f);
                    node.params[kSlotInput2] = ClampFloat(node.params[kSlotInput2], 0.0f, 20.0f);
                }
            }
        }
        parsed.nodes.push_back(node);
    }
    if (outputCount != 1) {
        return false;
    }
    parsed.nextId = nodes.size() > 0 ? 1 : 0;
    for (const GraphNode& node : parsed.nodes) {
        parsed.nextId = std::max(parsed.nextId, node.id + 1);
    }
    for (const json& entry : links) {
        if (!entry.is_object() || !entry.contains("fromNode") || !entry.contains("fromPin") ||
            !entry.contains("toNode") || !entry.contains("toPin") ||
            !entry["fromNode"].is_number_integer() || !entry["fromPin"].is_number_integer() ||
            !entry["toNode"].is_number_integer() || !entry["toPin"].is_number_integer()) {
            return false;
        }
        const int fromNode = entry["fromNode"].get<int>();
        const int fromPin = entry["fromPin"].get<int>();
        const int toNode = entry["toNode"].get<int>();
        const int toPin = entry["toPin"].get<int>();
        if (!Connect(parsed, fromNode, fromPin, toNode, toPin)) {
            return false;
        }
    }
    outGraph = std::move(parsed);
    return true;
}

} // namespace material
} // namespace intro
