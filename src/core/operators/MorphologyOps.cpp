#include "MorphologyOps.h"
#include <algorithm>
#include <sstream>

namespace
{
/**
 * @brief 创建前景极性参数定义（默认保持 OpenCV 亮前景标准以兼容既有流程）
 * @return 前景极性 ComboBox 参数
 */
OpParameter CreatePolarityParam()
{
    OpParameter polarityParam;
    polarityParam.Name = "polarity";
    polarityParam.DisplayName = "前景极性 (Foreground Polarity)";
    polarityParam.Type = ParamType::ComboBox;
    polarityParam.Value = 0;
    polarityParam.EnumOptions = {
        "亮前景 / 白色目标 (OpenCV 标准)",
        "暗前景 / 黑色目标 (反转等价)"
    };
    return polarityParam;
}

/**
 * @brief 将结构元索引映射为 OpenCV 枚举值
 * @param shapeIdx 参数索引 (0=Rect, 1=Cross, 2=Ellipse)
 * @return OpenCV MORPH_* 结构元常量
 */
int ResolveMorphShape(int shapeIdx)
{
    if (shapeIdx == 1)
    {
        return cv::MORPH_CROSS;
    }
    if (shapeIdx == 2)
    {
        return cv::MORPH_ELLIPSE;
    }
    return cv::MORPH_RECT;
}

/**
 * @brief 获取结构元在 C++/Python 生成代码中的枚举字面量
 * @param shapeIdx 参数索引
 * @param isPython true 返回 cv2.*，false 返回 cv::*
 * @return 枚举字面量字符串
 */
std::string ResolveMorphShapeLiteral(int shapeIdx, bool isPython)
{
    const std::string prefix = isPython ? "cv2." : "cv::";
    if (shapeIdx == 1)
    {
        return prefix + "MORPH_CROSS";
    }
    if (shapeIdx == 2)
    {
        return prefix + "MORPH_ELLIPSE";
    }
    return prefix + "MORPH_RECT";
}

/**
 * @brief 将尺寸规范化为 >= 1 的奇数
 * @param ksize 原始核尺寸
 * @return 合法的奇数核尺寸
 */
int NormalizeOddKernelSize(int ksize)
{
    int normalized = std::max(1, ksize);
    if (normalized % 2 == 0)
    {
        normalized += 1;
    }
    return normalized;
}

/**
 * @brief 将任意输入图像转为 HITMISS 所需的 CV_8UC1 图像
 * @param input 输入图像
 * @return 单通道 8 位灰度/二值图像
 */
cv::Mat EnsureGray8UForHitMiss(const cv::Mat& input)
{
    cv::Mat gray;
    if (input.channels() == 4)
    {
        cv::cvtColor(input, gray, cv::COLOR_BGRA2GRAY);
    }
    else if (input.channels() == 3)
    {
        cv::cvtColor(input, gray, cv::COLOR_BGR2GRAY);
    }
    else
    {
        gray = input;
    }

    if (gray.depth() != CV_8U)
    {
        cv::Mat converted;
        gray.convertTo(converted, CV_8U);
        return converted;
    }
    return gray;
}
}

// ---------------- DilateOp ----------------
DilateOp::DilateOp()
{
    OpParameter shapeParam;
    shapeParam.Name = "shape";
    shapeParam.DisplayName = "结构元形状 (Shape)";
    shapeParam.Type = ParamType::ComboBox;
    shapeParam.Value = 0;
    shapeParam.EnumOptions = { "矩形 (Rect)", "十字交叉 (Cross)", "椭圆 (Ellipse)" };
    _params.push_back(shapeParam);

    OpParameter ksizeParam;
    ksizeParam.Name = "ksize";
    ksizeParam.DisplayName = "结构元尺寸 (Size)";
    ksizeParam.Type = ParamType::IntSlider;
    ksizeParam.Value = 3;
    ksizeParam.MinValue = 1;
    ksizeParam.MaxValue = 31;
    ksizeParam.Step = 2;
    _params.push_back(ksizeParam);

    OpParameter iterParam;
    iterParam.Name = "iterations";
    iterParam.DisplayName = "迭代次数 (Iterations)";
    iterParam.Type = ParamType::IntSlider;
    iterParam.Value = 1;
    iterParam.MinValue = 1;
    iterParam.MaxValue = 10;
    iterParam.Step = 1;
    _params.push_back(iterParam);

    _params.push_back(CreatePolarityParam());
}

std::string DilateOp::GetPrincipleDoc() const
{
    return "### 📘 算子原理：形态学膨胀 (dilate)\n\n"
           "**【核心思想】**\n"
           "OpenCV 默认以高亮（白色 255）作为前景目标，膨胀即取核覆盖区域内的局部最大值，使白色目标向外扩张生长。\n"
           "⚠️ 当图像前景为暗色目标（黑字/黑件 + 亮背景）时，若直接膨胀白色背景会导致暗目标反而缩小；此时可将 **前景极性** 切换为 **暗前景 / 黑色目标**，系统将按对偶原理等价扩张暗目标。\n\n"
           "**【数学模型 / 运算公式】**\n"
           "```\n"
           "   亮前景标准: dst(x, y) = max_{(i,j)∈B} src(x + i, y + j)\n"
           "   暗前景等价: dst(x, y) = min_{(i,j)∈B} src(x + i, y + j)  (= 反转后膨胀再反转)\n"
           "```\n\n"
           "**【符号与参数解析】**\n"
           "- **shape**：结构元几何形状（矩形 Rect、十字 Cross、椭圆 Ellipse）；\n"
           "- **ksize**：结构元尺寸（奇数，如 3×3, 5×5）；\n"
           "- **iterations**：膨胀迭代连乘次数；\n"
           "- **polarity**：目标前景极性（亮目标 vs 暗目标）。\n\n"
           "**【工程应用建议】**\n"
           "- 填补前景内部孔洞、桥接断裂的边缘线条、连接邻近零件。";
}

bool DilateOp::Process(const cv::Mat& input, cv::Mat& output, std::string& errorMsg)
{
    if (input.empty())
    {
        errorMsg = "输入图像为空";
        return false;
    }

    int shapeIdx = _params[0].GetInt();
    int ksize = NormalizeOddKernelSize(_params[1].GetInt());
    int iters = std::max(1, _params[2].GetInt());
    int polarity = (_params.size() > 3) ? _params[3].GetInt() : 0;
    int cvShape = ResolveMorphShape(shapeIdx);

    try
    {
        cv::Mat element = cv::getStructuringElement(cvShape, cv::Size(ksize, ksize));
        if (polarity == 1)
        {
            // 暗前景膨胀等价于反转后膨胀再反转，即原图腐蚀（对偶性）
            cv::erode(input, output, element, cv::Point(-1, -1), iters);
        }
        else
        {
            cv::dilate(input, output, element, cv::Point(-1, -1), iters);
        }
        return true;
    }
    catch (const cv::Exception& e)
    {
        errorMsg = e.what();
        return false;
    }
}

std::string DilateOp::GenerateCppCode(const std::string& inVar, const std::string& outVar) const
{
    int shapeIdx = _params[0].GetInt();
    int ksize = NormalizeOddKernelSize(_params[1].GetInt());
    int iters = std::max(1, _params[2].GetInt());
    int polarity = (_params.size() > 3) ? _params[3].GetInt() : 0;
    std::string shapeStr = ResolveMorphShapeLiteral(shapeIdx, false);
    std::string funcCall = (polarity == 1) ? "cv::erode" : "cv::dilate";
    std::string comment = (polarity == 1)
        ? "// 形态学膨胀参数配置 (暗前景目标: 对偶等价于对亮背景腐蚀)"
        : "// 形态学膨胀参数配置 (亮前景目标: OpenCV 标准膨胀)";

    std::stringstream ss;
    ss << comment << "\n"
       << "int morphShape = " << shapeStr << ";\n"
       << "int ksize = " << ksize << ";             // 结构元尺寸\n"
       << "int iterations = " << iters << ";        // 迭代次数\n"
       << "cv::Mat element = cv::getStructuringElement(morphShape, cv::Size(ksize, ksize));\n"
       << funcCall << "(" << inVar << ", " << outVar << ", element, cv::Point(-1, -1), iterations);";
    return ss.str();
}

std::string DilateOp::GeneratePythonCode(const std::string& inVar, const std::string& outVar) const
{
    int shapeIdx = _params[0].GetInt();
    int ksize = NormalizeOddKernelSize(_params[1].GetInt());
    int iters = std::max(1, _params[2].GetInt());
    int polarity = (_params.size() > 3) ? _params[3].GetInt() : 0;
    std::string shapeStr = ResolveMorphShapeLiteral(shapeIdx, true);
    std::string funcCall = (polarity == 1) ? "cv2.erode" : "cv2.dilate";
    std::string comment = (polarity == 1)
        ? "# 形态学膨胀参数配置 (暗前景目标: 对偶等价于对亮背景腐蚀)"
        : "# 形态学膨胀参数配置 (亮前景目标: OpenCV 标准膨胀)";

    std::stringstream ss;
    ss << comment << "\n"
       << "morph_shape = " << shapeStr << "\n"
       << "ksize = (" << ksize << ", " << ksize << ")         # 结构元尺寸\n"
       << "iterations = " << iters << "             # 迭代次数\n"
       << "element = cv2.getStructuringElement(morph_shape, ksize)\n"
       << outVar << " = " << funcCall << "(" << inVar << ", element, iterations=iterations)";
    return ss.str();
}

// ---------------- ErodeOp ----------------
ErodeOp::ErodeOp()
{
    OpParameter shapeParam;
    shapeParam.Name = "shape";
    shapeParam.DisplayName = "结构元形状 (Shape)";
    shapeParam.Type = ParamType::ComboBox;
    shapeParam.Value = 0;
    shapeParam.EnumOptions = { "矩形 (Rect)", "十字交叉 (Cross)", "椭圆 (Ellipse)" };
    _params.push_back(shapeParam);

    OpParameter ksizeParam;
    ksizeParam.Name = "ksize";
    ksizeParam.DisplayName = "结构元尺寸 (Size)";
    ksizeParam.Type = ParamType::IntSlider;
    ksizeParam.Value = 3;
    ksizeParam.MinValue = 1;
    ksizeParam.MaxValue = 31;
    ksizeParam.Step = 2;
    _params.push_back(ksizeParam);

    OpParameter iterParam;
    iterParam.Name = "iterations";
    iterParam.DisplayName = "迭代次数 (Iterations)";
    iterParam.Type = ParamType::IntSlider;
    iterParam.Value = 1;
    iterParam.MinValue = 1;
    iterParam.MaxValue = 10;
    iterParam.Step = 1;
    _params.push_back(iterParam);

    _params.push_back(CreatePolarityParam());
}

std::string ErodeOp::GetPrincipleDoc() const
{
    return "### 📘 算子原理：形态学腐蚀 (erode)\n\n"
           "**【核心思想】**\n"
           "OpenCV 默认以高亮（白色 255）作为前景目标，腐蚀即取核覆盖区域内的局部最小值，使白色目标边界收缩并消除孤立白噪点。\n"
           "⚠️ 当图像前景为暗色目标（黑字/黑件 + 亮背景）时，若直接腐蚀白色背景会导致暗目标反而变粗；此时可将 **前景极性** 切换为 **暗前景 / 黑色目标**，系统将按对偶原理等价收缩暗目标。\n\n"
           "**【数学模型 / 运算公式】**\n"
           "```\n"
           "   亮前景标准: dst(x, y) = min_{(i,j)∈B} src(x + i, y + j)\n"
           "   暗前景等价: dst(x, y) = max_{(i,j)∈B} src(x + i, y + j)  (= 反转后腐蚀再反转)\n"
           "```\n\n"
           "**【符号与参数解析】**\n"
           "- **shape**：结构元核形状；\n"
           "- **ksize**：结构元核尺寸；\n"
           "- **iterations**：腐蚀迭代次数；\n"
           "- **polarity**：目标前景极性（亮目标 vs 暗目标）。\n\n"
           "**【工程应用建议】**\n"
           "- 消除细小毛刺、去除微小颗粒干扰、分离轻微粘连的接触工件。";
}

bool ErodeOp::Process(const cv::Mat& input, cv::Mat& output, std::string& errorMsg)
{
    if (input.empty())
    {
        errorMsg = "输入图像为空";
        return false;
    }

    int shapeIdx = _params[0].GetInt();
    int ksize = NormalizeOddKernelSize(_params[1].GetInt());
    int iters = std::max(1, _params[2].GetInt());
    int polarity = (_params.size() > 3) ? _params[3].GetInt() : 0;
    int cvShape = ResolveMorphShape(shapeIdx);

    try
    {
        cv::Mat element = cv::getStructuringElement(cvShape, cv::Size(ksize, ksize));
        if (polarity == 1)
        {
            // 暗前景腐蚀等价于反转后腐蚀再反转，即原图膨胀（对偶性）
            cv::dilate(input, output, element, cv::Point(-1, -1), iters);
        }
        else
        {
            cv::erode(input, output, element, cv::Point(-1, -1), iters);
        }
        return true;
    }
    catch (const cv::Exception& e)
    {
        errorMsg = e.what();
        return false;
    }
}

std::string ErodeOp::GenerateCppCode(const std::string& inVar, const std::string& outVar) const
{
    int shapeIdx = _params[0].GetInt();
    int ksize = NormalizeOddKernelSize(_params[1].GetInt());
    int iters = std::max(1, _params[2].GetInt());
    int polarity = (_params.size() > 3) ? _params[3].GetInt() : 0;
    std::string shapeStr = ResolveMorphShapeLiteral(shapeIdx, false);
    std::string funcCall = (polarity == 1) ? "cv::dilate" : "cv::erode";
    std::string comment = (polarity == 1)
        ? "// 形态学腐蚀参数配置 (暗前景目标: 对偶等价于对亮背景膨胀)"
        : "// 形态学腐蚀参数配置 (亮前景目标: OpenCV 标准腐蚀)";

    std::stringstream ss;
    ss << comment << "\n"
       << "int morphShape = " << shapeStr << ";\n"
       << "int ksize = " << ksize << ";             // 结构元尺寸\n"
       << "int iterations = " << iters << ";        // 迭代次数\n"
       << "cv::Mat element = cv::getStructuringElement(morphShape, cv::Size(ksize, ksize));\n"
       << funcCall << "(" << inVar << ", " << outVar << ", element, cv::Point(-1, -1), iterations);";
    return ss.str();
}

std::string ErodeOp::GeneratePythonCode(const std::string& inVar, const std::string& outVar) const
{
    int shapeIdx = _params[0].GetInt();
    int ksize = NormalizeOddKernelSize(_params[1].GetInt());
    int iters = std::max(1, _params[2].GetInt());
    int polarity = (_params.size() > 3) ? _params[3].GetInt() : 0;
    std::string shapeStr = ResolveMorphShapeLiteral(shapeIdx, true);
    std::string funcCall = (polarity == 1) ? "cv2.dilate" : "cv2.erode";
    std::string comment = (polarity == 1)
        ? "# 形态学腐蚀参数配置 (暗前景目标: 对偶等价于对亮背景膨胀)"
        : "# 形态学腐蚀参数配置 (亮前景目标: OpenCV 标准腐蚀)";

    std::stringstream ss;
    ss << comment << "\n"
       << "morph_shape = " << shapeStr << "\n"
       << "ksize = (" << ksize << ", " << ksize << ")         # 结构元尺寸\n"
       << "iterations = " << iters << "             # 迭代次数\n"
       << "element = cv2.getStructuringElement(morph_shape, ksize)\n"
       << outVar << " = " << funcCall << "(" << inVar << ", element, iterations=iterations)";
    return ss.str();
}

// ---------------- MorphologyExOp ----------------
MorphologyExOp::MorphologyExOp()
{
    OpParameter opParam;
    opParam.Name = "op";
    opParam.DisplayName = "形态学操作类型 (Operation)";
    opParam.Type = ParamType::ComboBox;
    opParam.Value = 0; // Open
    opParam.EnumOptions = {
        "开运算 (Open - 先腐蚀后膨胀: 消除孤立点)",
        "闭运算 (Close - 先膨胀后腐蚀: 填充微小孔洞)",
        "形态学梯度 (Gradient - 膨胀减腐蚀: 提取边缘轮廓)",
        "顶帽运算 (TopHat - 原图减开运算: 提取高亮细小特征)",
        "黑帽运算 (BlackHat - 闭运算减原图: 提取暗色细小特征)",
        "击中击不中 (HitMiss - 形状精确结构模式匹配)"
    };
    _params.push_back(opParam);

    OpParameter shapeParam;
    shapeParam.Name = "shape";
    shapeParam.DisplayName = "结构元形状 (Shape)";
    shapeParam.Type = ParamType::ComboBox;
    shapeParam.Value = 0;
    shapeParam.EnumOptions = { "矩形 (Rect)", "十字交叉 (Cross)", "椭圆 (Ellipse)" };
    _params.push_back(shapeParam);

    OpParameter ksizeParam;
    ksizeParam.Name = "ksize";
    ksizeParam.DisplayName = "结构元尺寸 (Size)";
    ksizeParam.Type = ParamType::IntSlider;
    ksizeParam.Value = 5;
    ksizeParam.MinValue = 1;
    ksizeParam.MaxValue = 31;
    ksizeParam.Step = 2;
    _params.push_back(ksizeParam);

    _params.push_back(CreatePolarityParam());
}

std::string MorphologyExOp::GetPrincipleDoc() const
{
    return "### 📘 算子原理：高级组合形态学变换 (morphologyEx)\n\n"
           "**【核心思想】**\n"
           "通过腐蚀与膨胀的代数组合与差分，实现去除孤立杂点、封闭微小断裂、提取内外边缘轮廓以及分离非均匀光照背景下的亮暗特征。\n"
           "⚠️ OpenCV 默认前景为白色（255）。若目标为黑色（0），请将 **前景极性** 切换为 **暗前景 / 黑色目标**，系统将按对偶关系自动互换 Open↔Close 与 TopHat↔BlackHat。\n\n"
           "**【六大经典形态学数学模型】**\n"
           "```\n"
           "   1. 开运算 (Open):     dst = (src ⊖ B) ⊕ B         (消除孤立细丝与噪点)\n"
           "   2. 闭运算 (Close):    dst = (src ⊕ B) ⊖ B         (填补细小空洞与裂缝)\n"
           "   3. 基本梯度 (Grad):   dst = (src ⊕ B) - (src ⊖ B) (提取物体边界轮廓)\n"
           "   4. 顶帽 (TopHat):     dst = src - Open(src)       (提取比周围更亮的微小特征)\n"
           "   5. 黑帽 (BlackHat):   dst = Close(src) - src      (提取比周围更暗的微小特征)\n"
           "   6. 击中击不中 (HitMiss): 精确拓扑细化与特定骨架特征点匹配 (自动转单通道 CV_8UC1)\n"
           "```\n\n"
           "**【工程应用建议】**\n"
           "- 顶帽/黑帽常用于不均匀光照下的晶圆划痕、金属印字背景均衡与微小缺陷提取。";
}

namespace
{
/**
 * @brief 根据操作索引与前景极性解析实际执行的 OpenCV morphologyEx 操作码
 * @param opIdx 用户选择的形态学操作索引 (0..5)
 * @param polarity 前景极性 (0=亮前景, 1=暗前景)
 * @return OpenCV MORPH_* 操作枚举值
 */
int ResolveMorphExOp(int opIdx, int polarity)
{
    if (polarity == 1)
    {
        if (opIdx == 0)
        {
            return cv::MORPH_CLOSE;
        }
        if (opIdx == 1)
        {
            return cv::MORPH_OPEN;
        }
        if (opIdx == 3)
        {
            return cv::MORPH_BLACKHAT;
        }
        if (opIdx == 4)
        {
            return cv::MORPH_TOPHAT;
        }
    }

    if (opIdx == 1)
    {
        return cv::MORPH_CLOSE;
    }
    if (opIdx == 2)
    {
        return cv::MORPH_GRADIENT;
    }
    if (opIdx == 3)
    {
        return cv::MORPH_TOPHAT;
    }
    if (opIdx == 4)
    {
        return cv::MORPH_BLACKHAT;
    }
    if (opIdx == 5)
    {
        return cv::MORPH_HITMISS;
    }
    return cv::MORPH_OPEN;
}

/**
 * @brief 解析组合形态学操作在生成代码中的名称与描述
 */
std::string ResolveMorphExOpLiteral(int opIdx, int polarity, bool isPython, std::string& outDesc)
{
    int effectiveOp = ResolveMorphExOp(opIdx, polarity);
    const std::string prefix = isPython ? "cv2." : "cv::";
    if (effectiveOp == cv::MORPH_CLOSE)
    {
        outDesc = (polarity == 1) ? "暗前景开运算 (对偶执行 MORPH_CLOSE)" : "闭运算 (先膨胀后腐蚀)";
        return prefix + "MORPH_CLOSE";
    }
    if (effectiveOp == cv::MORPH_GRADIENT)
    {
        outDesc = "形态学梯度 (提取边缘)";
        return prefix + "MORPH_GRADIENT";
    }
    if (effectiveOp == cv::MORPH_TOPHAT)
    {
        outDesc = (polarity == 1) ? "暗前景黑帽 (对偶执行 MORPH_TOPHAT)" : "顶帽运算";
        return prefix + "MORPH_TOPHAT";
    }
    if (effectiveOp == cv::MORPH_BLACKHAT)
    {
        outDesc = (polarity == 1) ? "暗前景顶帽 (对偶执行 MORPH_BLACKHAT)" : "黑帽运算";
        return prefix + "MORPH_BLACKHAT";
    }
    if (effectiveOp == cv::MORPH_HITMISS)
    {
        outDesc = (polarity == 1) ? "暗前景击中击不中" : "击中击不中";
        return prefix + "MORPH_HITMISS";
    }
    outDesc = (polarity == 1) ? "暗前景闭运算 (对偶执行 MORPH_OPEN)" : "开运算 (先腐蚀后膨胀)";
    return prefix + "MORPH_OPEN";
}
}

bool MorphologyExOp::Process(const cv::Mat& input, cv::Mat& output, std::string& errorMsg)
{
    if (input.empty())
    {
        errorMsg = "输入图像为空";
        return false;
    }

    int opIdx = _params[0].GetInt();
    int shapeIdx = _params[1].GetInt();
    int ksize = NormalizeOddKernelSize(_params[2].GetInt());
    int polarity = (_params.size() > 3) ? _params[3].GetInt() : 0;

    int cvOp = ResolveMorphExOp(opIdx, polarity);
    int cvShape = ResolveMorphShape(shapeIdx);

    try
    {
        cv::Mat element = cv::getStructuringElement(cvShape, cv::Size(ksize, ksize));
        if (cvOp == cv::MORPH_HITMISS)
        {
            // OpenCV MORPH_HITMISS 强制要求 CV_8UC1 输入
            cv::Mat gray8u = EnsureGray8UForHitMiss(input);
            if (polarity == 1)
            {
                cv::Mat inverted;
                cv::bitwise_not(gray8u, inverted);
                cv::morphologyEx(inverted, output, cv::MORPH_HITMISS, element);
            }
            else
            {
                cv::morphologyEx(gray8u, output, cv::MORPH_HITMISS, element);
            }
            return true;
        }

        cv::morphologyEx(input, output, cvOp, element);
        return true;
    }
    catch (const cv::Exception& e)
    {
        errorMsg = e.what();
        return false;
    }
}

std::string MorphologyExOp::GenerateCppCode(const std::string& inVar, const std::string& outVar) const
{
    int opIdx = _params[0].GetInt();
    int shapeIdx = _params[1].GetInt();
    int ksize = NormalizeOddKernelSize(_params[2].GetInt());
    int polarity = (_params.size() > 3) ? _params[3].GetInt() : 0;

    std::string desc;
    std::string opStr = ResolveMorphExOpLiteral(opIdx, polarity, false, desc);
    std::string shapeStr = ResolveMorphShapeLiteral(shapeIdx, false);

    std::stringstream ss;
    ss << "// 高级形态学操作: " << desc << "\n"
       << "int morphOp = " << opStr << ";\n"
       << "int morphShape = " << shapeStr << ";\n"
       << "int ksize = " << ksize << ";             // 结构元尺寸\n"
       << "cv::Mat element = cv::getStructuringElement(morphShape, cv::Size(ksize, ksize));\n";
    if (opIdx == 5)
    {
        ss << "cv::Mat hitmissGray;\n"
           << "if (" << inVar << ".channels() == 4) { cv::cvtColor(" << inVar << ", hitmissGray, cv::COLOR_BGRA2GRAY); }\n"
           << "else if (" << inVar << ".channels() == 3) { cv::cvtColor(" << inVar << ", hitmissGray, cv::COLOR_BGR2GRAY); }\n"
           << "else { hitmissGray = " << inVar << "; }\n"
           << "if (hitmissGray.depth() != CV_8U) { hitmissGray.convertTo(hitmissGray, CV_8U); }\n";
        if (polarity == 1)
        {
            ss << "cv::bitwise_not(hitmissGray, hitmissGray);\n";
        }
        ss << "cv::morphologyEx(hitmissGray, " << outVar << ", morphOp, element);";
    }
    else
    {
        ss << "cv::morphologyEx(" << inVar << ", " << outVar << ", morphOp, element);";
    }
    return ss.str();
}

std::string MorphologyExOp::GeneratePythonCode(const std::string& inVar, const std::string& outVar) const
{
    int opIdx = _params[0].GetInt();
    int shapeIdx = _params[1].GetInt();
    int ksize = NormalizeOddKernelSize(_params[2].GetInt());
    int polarity = (_params.size() > 3) ? _params[3].GetInt() : 0;

    std::string desc;
    std::string opStr = ResolveMorphExOpLiteral(opIdx, polarity, true, desc);
    std::string shapeStr = ResolveMorphShapeLiteral(shapeIdx, true);

    std::stringstream ss;
    ss << "# 高级形态学操作: " << desc << "\n"
       << "morph_op = " << opStr << "\n"
       << "morph_shape = " << shapeStr << "\n"
       << "ksize = (" << ksize << ", " << ksize << ")         # 结构元尺寸\n"
       << "element = cv2.getStructuringElement(morph_shape, ksize)\n";
    if (opIdx == 5)
    {
        ss << "if len(" << inVar << ".shape) == 3 and " << inVar << ".shape[2] == 4:\n"
           << "    _hitmiss_src = cv2.cvtColor(" << inVar << ", cv2.COLOR_BGRA2GRAY)\n"
           << "elif len(" << inVar << ".shape) == 3:\n"
           << "    _hitmiss_src = cv2.cvtColor(" << inVar << ", cv2.COLOR_BGR2GRAY)\n"
           << "else:\n"
           << "    _hitmiss_src = " << inVar << "\n"
           << "if _hitmiss_src.dtype != np.uint8:\n"
           << "    _hitmiss_src = _hitmiss_src.astype(np.uint8)\n";
        if (polarity == 1)
        {
            ss << "_hitmiss_src = cv2.bitwise_not(_hitmiss_src)\n";
        }
        ss << outVar << " = cv2.morphologyEx(_hitmiss_src, morph_op, element)";
    }
    else
    {
        ss << outVar << " = cv2.morphologyEx(" << inVar << ", morph_op, element)";
    }
    return ss.str();
}
