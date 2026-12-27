#pragma once

#include <array>
#include <string>
#include <vector>

#include "core/common.h"

namespace intro {
namespace material {

constexpr int kParamCount = 36;
constexpr int kMaxNodes = 32;
constexpr int kMaxLinks = 64;
constexpr int kMaxNodeInputs = 6;
constexpr int kMaxNodeOutputs = 6;
// Dense output-slot table used by the GPU evaluator. Every linked output
// consumes one slot, so this equals kMaxLinks. Keep in sync with
// MAX_OUTPUT_SLOTS in shaders/material/material_eval.comp.
constexpr int kMaxOutputSlots = 64;

// Keep these numeric values in sync with shaders/material/material_eval.comp.
enum class NodeType : int {
    TexCoord = 0,
    Mapping = 1,
    Noise = 2,
    Voronoi = 3,
    Wave = 4,
    Checker = 5,
    ColorRamp = 6,
    MixColor = 7,
    Math = 8,
    Bump = 9,
    Principled = 10,
    Output = 11,
    Image = 12,
    Count = 13,
};

enum class PinKind : int {
    Float = 0,
    Color = 1,
    Vector = 2,
    Shader = 3,
};

enum class ParamKind : int {
    Float,
    Color,
    Enum,
    Ramp,
    Info,
    Image,
};

enum class EnumKind : int {
    None,
    RampInterpolation,
    BlendMode,
    MathOperation,
    WaveType,
    ImageExtension,
    ImageInterpolation,
};

// Slots inside GraphNode::params. Colors are stored as sRGB triples.
enum ParamSlot : int {
    kSlotInput0 = 0,
    kSlotInput1 = 1,
    kSlotInput2 = 2,
    kSlotInput3 = 3,
    kSlotInput4 = 4,
    kSlotColorA = 5, // r, g, b
    kSlotColorB = 8,
    kSlotColorC = 11,
    kSlotMode = 14,
    kSlotRampMode = 15,
    kSlotRampStops = 16,
    kSlotRampPosition0 = 17, // four positions
    kSlotRampColor0 = 21,    // four RGB triples: 21..32
    // Blender Image Texture interpolation: 0 linear, 1 cubic, 2 closest.
    kSlotImageInterpolation = 33,
};

struct PinDesc {
    const char* name = "";
    PinKind kind = PinKind::Float;
    int defaultSlot = -1; // -1: texture coordinate fallback, or linked-only.
};

struct ParamDesc {
    const char* label = "";
    ParamKind kind = ParamKind::Float;
    int slot = 0;
    float minValue = 0.0f;
    float maxValue = 1.0f;
    int pin = -1; // Input pin driven by this parameter, -1 when never linked.
    EnumKind enumKind = EnumKind::None;
};

struct NodeDesc {
    NodeType type = NodeType::TexCoord;
    const char* title = "";
    const char* subtitle = "";
    const char* category = "";
    Color header{};
    int inputCount = 0;
    PinDesc inputs[kMaxNodeInputs];
    int outputCount = 0;
    PinDesc outputs[kMaxNodeOutputs];
    std::vector<ParamDesc> params;
};

struct GraphNode {
    int id = 0;
    NodeType type = NodeType::Noise;
    float x = 0.0f;
    float y = 0.0f;
    std::array<float, kParamCount> params{};
    // UTF-8 path of the external image for NodeType::Image. Relative paths
    // are resolved against the project root; absolute paths are kept as-is.
    std::string imagePath;
};

struct GraphLink {
    int fromNode = -1;
    int fromPin = 0;
    int toNode = -1;
    int toPin = 0;
};

struct Graph {
    std::vector<GraphNode> nodes;
    std::vector<GraphLink> links;
    int nextId = 1;
};

const NodeDesc& NodeInfo(NodeType type);
const std::vector<const char*>& EnumOptions(EnumKind kind);
const char* EnumLabel(EnumKind kind, int index);
int EnumOptionCount(EnumKind kind);
int ParamColorSlot(const GraphNode& node, int slot);

std::array<float, kParamCount> DefaultNodeParams(NodeType type);
Graph MakeDefaultGraph();
GraphNode* FindNode(Graph& graph, int id);
const GraphNode* FindNode(const Graph& graph, int id);
int FindNodeIndex(const Graph& graph, int id);
int AddNode(Graph& graph, NodeType type, float x, float y);
bool DeleteNode(Graph& graph, int id);
int DuplicateNode(Graph& graph, int id, float offset = 26.0f);
bool PinKindCompatible(PinKind from, PinKind to);
bool CanConnect(const Graph& graph, int fromNode, int fromPin, int toNode, int toPin,
                std::string* reason = nullptr);
// Adds a link, replacing any existing link feeding the same input. Returns true
// when the graph changed. A rejected connection leaves the graph untouched.
bool Connect(Graph& graph, int fromNode, int fromPin, int toNode, int toPin);
bool RemoveLink(Graph& graph, int linkIndex);
bool RemoveLinkAtInput(Graph& graph, int toNode, int toPin);
int LinkAtInput(const Graph& graph, int toNode, int toPin);
bool IsInputConnected(const Graph& graph, int nodeId, int pin);
void DisconnectInput(Graph& graph, int nodeId, int pin);
// Removes every node that cannot reach Material Output and renumbers nothing.
void PruneUnusedNodes(Graph& graph);

bool RampAddStop(Graph& graph, int nodeId);
bool RampRemoveStop(Graph& graph, int nodeId, int stopIndex);
void RampSanitize(GraphNode& node);
void RampMoveStop(GraphNode& node, int stopIndex, float position);
Vec3 RampSample(const GraphNode& node, float factor);

std::string SerializeGraph(const Graph& graph);
bool DeserializeGraph(const std::string& jsonText, Graph& outGraph);

} // namespace material
} // namespace intro
