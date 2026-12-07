#include "core/OpRegistry.h"
#include "core/FlowNodeRegistry.h"
#include "core/PipelineContext.h"
#include "bll/FlowGraph.h"
#include "core/operators/ContourOps.h"
#include "core/operators/FeatureOps.h"
#include "core/operators/FilterOps.h"
#include "core/operators/GeneralOps.h"
#include "core/operators/IndustrialOps.h"
#include "core/operators/InteractiveMaskOp.h"
#include "bll/PipelineManager.h"
#include "bll/ProjectManager.h"
#include "codegen/CppCodeGenerator.h"
#include "codegen/PythonCodeGenerator.h"
#include "utils/ImageIoUtils.h"
#include "utils/MatUtils.h"
#include "utils/AppSettings.h"
#include "core/OperatorMetadata.h"
#include "bll/PipelineValidator.h"
#include "detection/DetectionTask.h"
#include "detection/InspectionRuleEngine.h"
#include "detection/ObjectCounter.h"
#include "detection/DefectDetector.h"
#include "detection/GeometryMeasurement.h"
#include "detection/DetectionExecutor.h"
#include "detection/DetectionTaskManager.h"
#include "ai/IAiProvider.h"
#include "ai/OpenAiCompatibleProvider.h"
#include "ai/AiConfigManager.h"
#include "ai/OperatorKnowledgeBase.h"
#include "ai/AiResponseValidator.h"
#include "ai/AiDetectionPlanner.h"
#include <QCoreApplication>
#include <QEventLoop>
#include <QTimer>
#include <QFile>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace
{
void Require(bool condition, const std::string& message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

class ThrowingOp final : public IOpNode
{
public:
    OpCategory GetCategory() const override { return OpCategory::ImageFilter; }
    std::string GetName() const override { return "ThrowingTest"; }
    std::string GetDisplayName() const override { return "Throwing Test"; }
    std::string GetDescription() const override { return "Test operator"; }
    std::string GetPrincipleDoc() const override { return "Test"; }
    bool Process(const cv::Mat&, cv::Mat&, std::string&) override
    {
        throw std::runtime_error("expected test exception");
    }
    std::vector<OpParameter>& GetParameters() override { return _parameters; }
    const std::vector<OpParameter>& GetParameters() const override { return _parameters; }
    std::string GenerateCppCode(const std::string&, const std::string&) const override { return ""; }
    std::string GeneratePythonCode(const std::string&, const std::string&) const override { return ""; }
    std::unique_ptr<IOpNode> Clone() const override { return std::make_unique<ThrowingOp>(*this); }

private:
    std::vector<OpParameter> _parameters;
};

void TestRegistryAndParameterValidation()
{
    OpRegistry::Instance().RegisterAllBuiltinOperators();
    Require(OpRegistry::Instance().GetAllOperators().size() >= 60, "expected at least 60 registered operators");

    GaussianBlurOp gaussian;
    Require(gaussian.SetParameter("ksize", 7), "valid integer parameter was rejected");
    Require(!gaussian.SetParameter("ksize", 1000), "out-of-range parameter was accepted");
    Require(!gaussian.SetParameter("ksize", 7.0), "wrong parameter type was accepted");
}

void TestGeneralOperators()
{
    std::string error;
    cv::Mat input(64, 64, CV_8UC3, cv::Scalar(10, 80, 220));
    cv::rectangle(input, cv::Rect(16, 16, 24, 24), cv::Scalar(200, 40, 20), -1);
    PipelineContext::Instance().SetSourceImage(input);

    ChannelMergeOp merge;
    Require(merge.SetParameter("blueSource", 2), "failed to configure channel merge");
    cv::Mat merged;
    Require(merge.Process(input, merged, error), "channel merge failed: " + error);
    Require(merged.type() == CV_8UC3 && merged.at<cv::Vec3b>(0, 0)[0] == 220, "channel merge result is incorrect");

    NormalizeOp normalize;
    cv::Mat normalized;
    Require(normalize.Process(input, normalized, error), "normalize failed: " + error);
    double minValue = 0.0;
    double maxValue = 0.0;
    cv::minMaxLoc(normalized.reshape(1), &minValue, &maxValue);
    Require(minValue == 0.0 && maxValue == 255.0, "MINMAX normalization range is incorrect");

    SeparableFilterOp separable;
    cv::Mat filtered;
    Require(separable.Process(input, filtered, error), "separable filter failed: " + error);
    Require(filtered.size() == input.size(), "separable filter changed image size");

    AffineTransformOp affine;
    cv::Mat transformed;
    Require(affine.Process(input, transformed, error), "affine transform failed: " + error);
    Require(cv::norm(input, transformed, cv::NORM_INF) == 0.0, "identity affine transform changed pixels");

    ImageStatisticsOp statistics;
    Require(statistics.SetParameter("drawOverlay", false), "failed to disable statistics overlay");
    cv::Mat statisticsOutput;
    Require(statistics.Process(input, statisticsOutput, error), "statistics failed: " + error);
    Require(statistics.GetResults().size() == 12, "statistics did not produce four results per channel");

    HistogramCompareOp compare;
    cv::Mat comparisonOutput;
    Require(compare.Process(input, comparisonOutput, error), "histogram comparison failed: " + error);
    Require(compare.GetResults().size() == 1, "histogram comparison score is missing");

    HistogramMatchOp histogramMatch;
    cv::Mat matched;
    Require(histogramMatch.Process(input, matched, error), "histogram matching failed: " + error);
    Require(matched.size() == input.size(), "histogram matching changed image size");

    cv::Mat shapeImage = cv::Mat::zeros(100, 100, CV_8UC1);
    cv::circle(shapeImage, cv::Point(50, 50), 20, cv::Scalar(255), -1);
    MomentsHuOp moments;
    cv::Mat momentsOutput;
    Require(moments.Process(shapeImage, momentsOutput, error), "moments calculation failed: " + error);
    Require(moments.GetResults().size() == 10, "moments result set is incomplete");
}

void TestTemplateMatching()
{
    cv::Mat input = cv::Mat::zeros(120, 120, CV_8UC1);
    cv::Mat pattern = cv::Mat::zeros(16, 16, CV_8UC1);
    cv::rectangle(pattern, cv::Rect(2, 2, 5, 11), cv::Scalar(180), -1);
    cv::circle(pattern, cv::Point(11, 5), 3, cv::Scalar(255), -1);
    cv::line(pattern, cv::Point(8, 14), cv::Point(15, 8), cv::Scalar(90), 2);
    pattern.copyTo(input(cv::Rect(12, 18, pattern.cols, pattern.rows)));
    pattern.copyTo(input(cv::Rect(76, 72, pattern.cols, pattern.rows)));
    PipelineContext::Instance().SetSourceImage(input);

    MatchTemplateOp match;
    Require(match.SetParameter("method", 1), "failed to select SQDIFF_NORMED");
    Require(match.SetParameter("roiX", 12), "failed to set template X");
    Require(match.SetParameter("roiY", 18), "failed to set template Y");
    Require(match.SetParameter("roiW", pattern.cols), "failed to set template width");
    Require(match.SetParameter("roiH", pattern.rows), "failed to set template height");
    Require(match.SetParameter("scoreThreshold", 0.99), "failed to set template score threshold");

    std::string error;
    cv::Mat output;
    Require(match.Process(input, output, error), "single template matching failed: " + error);
    Require(match.GetResults().size() >= 4, "single template matching results are missing");

    Require(match.SetParameter("multiMatch", true), "failed to enable multi match");
    Require(match.Process(input, output, error), "multi template matching failed: " + error);
    const auto countResult = std::find_if(match.GetResults().begin(), match.GetResults().end(), [](const OpResultItem& item) {
        return item.Name == "match.count";
    });
    Require(countResult != match.GetResults().end(), "multi template count is missing");
    Require(std::get<std::int64_t>(countResult->Value) == 2, "multi template suppression returned duplicate matches");
}

void TestRansacCircle()
{
    cv::Mat circleImage = cv::Mat::zeros(180, 180, CV_8UC1);
    cv::circle(circleImage, cv::Point(90, 90), 45, cv::Scalar(255), 2, cv::LINE_AA);
    RansacFitCircleOp ransac;
    Require(ransac.SetParameter("maxIterations", 400), "failed to configure RANSAC iterations");
    Require(ransac.SetParameter("minRadius", 30), "failed to configure RANSAC minimum radius");
    Require(ransac.SetParameter("maxRadius", 60), "failed to configure RANSAC maximum radius");

    std::string error;
    cv::Mat output;
    Require(ransac.Process(circleImage, output, error), "RANSAC circle processing failed: " + error);
    Require(!ransac.GetResults().empty(), "RANSAC circle results are missing");
    const auto& results = ransac.GetResults();
    const auto radiusResult = std::find_if(results.begin(), results.end(), [](const OpResultItem& item) {
        return item.Name == "circle.radius";
    });
    Require(radiusResult != results.end(), "RANSAC did not find the synthetic circle");
    Require(std::abs(std::get<double>(radiusResult->Value) - 45.0) < 5.0, "RANSAC radius is outside tolerance");

    cv::Mat blankImage = cv::Mat::zeros(80, 80, CV_8UC1);
    Require(ransac.Process(blankImage, output, error), "RANSAC blank-image processing failed: " + error);
    const auto foundResult = std::find_if(ransac.GetResults().begin(), ransac.GetResults().end(), [](const OpResultItem& item) {
        return item.Name == "circle.found";
    });
    Require(foundResult != ransac.GetResults().end(), "RANSAC blank-image result is missing");
    Require(!std::get<bool>(foundResult->Value), "RANSAC reported a circle in a blank image");
}

void TestUtf8ImageIo()
{
    QTemporaryDir temporaryDirectory;
    Require(temporaryDirectory.isValid(), "failed to create temporary directory");
    const QString imagePath = temporaryDirectory.filePath(QString::fromUtf8("测试图像.png"));
    const cv::Mat expected(16, 20, CV_8UC3, cv::Scalar(15, 45, 90));

    std::string error;
    Require(ImageIoUtils::WriteImage(imagePath.toUtf8().constData(), expected, error), "UTF-8 image write failed: " + error);
    cv::Mat actual = ImageIoUtils::ReadImage(imagePath.toUtf8().constData(), cv::IMREAD_COLOR, error);
    Require(!actual.empty(), "UTF-8 image read failed: " + error);
    Require(cv::norm(expected, actual, cv::NORM_INF) == 0.0, "UTF-8 image round trip changed pixels");
}

void TestProjectRoundTripAndTransactionalLoad()
{
    PipelineManager sourcePipeline;
    auto match = std::make_unique<MatchTemplateOp>();
    const std::string templatePath = u8"D:/模板/参考图像.png";
    Require(match->SetParameter("tplSource", 2), "failed to set template source");
    Require(match->SetParameter("tplPath", templatePath), "failed to set template path");
    sourcePipeline.AddStep(std::move(match));

    QTemporaryDir temporaryDirectory;
    Require(temporaryDirectory.isValid(), "failed to create project temporary directory");
    const QString projectPath = temporaryDirectory.filePath("pipeline.json");
    QString error;
    Require(ProjectManager::SaveProject(sourcePipeline, projectPath, error), "project save failed: " + error.toStdString());

    PipelineManager loadedPipeline;
    Require(ProjectManager::LoadProject(loadedPipeline, projectPath, error), "project load failed: " + error.toStdString());
    Require(loadedPipeline.GetStepCount() == 1, "project step count changed after round trip");
    const OpParameter* loadedPath = loadedPipeline.GetStep(0)->GetOpNode()->FindParameter("tplPath");
    Require(loadedPath && loadedPath->GetString() == templatePath, "file path parameter was not preserved");

    const QString invalidPath = temporaryDirectory.filePath("invalid.json");
    QFile invalidFile(invalidPath);
    Require(invalidFile.open(QIODevice::WriteOnly | QIODevice::Text), "failed to create invalid project");
    invalidFile.write("{\"version\":\"1.0\",\"pipeline\":[{\"name\":\"UnknownOperator\",\"parameters\":{}}]}");
    invalidFile.close();
    Require(!ProjectManager::LoadProject(loadedPipeline, invalidPath, error), "invalid project was accepted");
    Require(loadedPipeline.GetStepCount() == 1, "failed project load modified the current pipeline");
}

void TestPipelineExceptionBoundary()
{
    PipelineManager pipeline;
    pipeline.SetSourceImage(cv::Mat(20, 20, CV_8UC1, cv::Scalar(100)));
    pipeline.AddStep(std::make_unique<ThrowingOp>());
    pipeline.AddStep(std::make_unique<NormalizeOp>());
    Require(!pipeline.Execute(true), "pipeline reported success after an operator exception");
    Require(pipeline.GetStep(0)->HasError(), "throwing step has no error message");
    Require(pipeline.GetStep(1)->GetOutputCache().empty(), "downstream cache was not cleared after failure");
}

void TestMatUtilsColorIntegrity()
{
    // 构造 OpenCV 格式 BGR 图像：左半边纯红 (B=0,G=0,R=255)，右半边纯蓝 (B=255,G=0,R=0)
    cv::Mat bgrMat(40, 40, CV_8UC3, cv::Scalar(0, 0, 255));
    cv::rectangle(bgrMat, cv::Rect(20, 0, 20, 40), cv::Scalar(255, 0, 0), -1);

    // 转换至 QImage
    QImage qimg = MatUtils::MatToQImage(bgrMat);
    Require(!qimg.isNull(), "MatToQImage returned null image");
    Require(qimg.width() == 40 && qimg.height() == 40, "QImage dimension mismatch");

    // 验证左半部红色区域 (Qt 中的 RGB 像素必须 Red=255, Blue=0, Green=0，严禁红蓝反转)
    QColor redPixel = qimg.pixelColor(5, 20);
    Require(redPixel.red() == 255 && redPixel.blue() == 0 && redPixel.green() == 0,
            "MatToQImage red-blue inverted: red pixel showed Blue=" + std::to_string(redPixel.blue()) + ", Red=" + std::to_string(redPixel.red()));

    // 验证右半部蓝色区域 (Qt 中的 RGB 像素必须 Blue=255, Red=0, Green=0)
    QColor bluePixel = qimg.pixelColor(25, 20);
    Require(bluePixel.blue() == 255 && bluePixel.red() == 0 && bluePixel.green() == 0,
            "MatToQImage red-blue inverted: blue pixel showed Red=" + std::to_string(bluePixel.red()) + ", Blue=" + std::to_string(bluePixel.blue()));

    // 验证从 QImage 还原回 cv::Mat
    cv::Mat roundTrip = MatUtils::QImageToMat(qimg);
    Require(!roundTrip.empty() && roundTrip.size() == bgrMat.size() && roundTrip.type() == bgrMat.type(),
            "QImageToMat failed to recreate correct cv::Mat");
    Require(cv::norm(bgrMat, roundTrip, cv::NORM_INF) == 0.0, "QImageToMat round-trip introduced pixel differences");
}

void TestPixelProbeFormatting()
{
    cv::Mat bgr(260, 260, CV_8UC3, cv::Scalar(7, 6, 5));
    bgr.at<cv::Vec3b>(200, 120) = cv::Vec3b(255, 255, 255);

    PixelProbeInfo pSmall = MatUtils::GetPixelInfo(bgr, 4, 5);
    PixelProbeInfo pLarge = MatUtils::GetPixelInfo(bgr, 120, 200);
    Require(pSmall.FormattedText.find("探针") == std::string::npos, "pixel text should not contain 探针");
    Require(pLarge.FormattedText.find("探针") == std::string::npos, "pixel text should not contain 探针");
    Require(pSmall.FormattedText.size() == pLarge.FormattedText.size(),
            "3-channel pixel probe text length varied across 1-digit and 3-digit coordinates/values");

    cv::Mat gray(260, 260, CV_8UC1, cv::Scalar(5));
    gray.at<uint8_t>(200, 120) = 250;
    PixelProbeInfo gSmall = MatUtils::GetPixelInfo(gray, 4, 5);
    PixelProbeInfo gLarge = MatUtils::GetPixelInfo(gray, 120, 200);
    Require(gSmall.FormattedText.size() == gLarge.FormattedText.size(),
            "1-channel pixel probe text length varied across coordinates/values");

    cv::Mat bgra(260, 260, CV_8UC4, cv::Scalar(7, 6, 5, 9));
    bgra.at<cv::Vec4b>(200, 120) = cv::Vec4b(255, 255, 255, 255);
    PixelProbeInfo aSmall = MatUtils::GetPixelInfo(bgra, 4, 5);
    PixelProbeInfo aLarge = MatUtils::GetPixelInfo(bgra, 120, 200);
    Require(aSmall.FormattedText.size() == aLarge.FormattedText.size(),
            "4-channel pixel probe text length varied across coordinates/values");

    PixelProbeInfo oob = MatUtils::GetPixelInfo(bgr, -1, 0);
    Require(oob.FormattedText == "位置超出图像范围", "unexpected out-of-bounds pixel probe text");
}

void TestContourVisibilityAndCanvasMode()
{
    std::string error;
    // 构造白底黑目标的二值图 (模拟二值化后纯白前景/背景)
    cv::Mat whiteBinary(100, 100, CV_8UC1, cv::Scalar(255));
    cv::rectangle(whiteBinary, cv::Rect(25, 25, 50, 50), cv::Scalar(0), -1);

    FindContoursOp op;
    Require(op.SetParameter("minArea", 100.0), "failed to set minArea");
    Require(op.SetParameter("thickness", 3), "failed to set line thickness");
    Require(op.SetParameter("highContrast", true), "failed to enable high contrast outline");

    // 1. 默认叠加模式
    Require(op.SetParameter("canvasMode", 0), "failed to set canvasMode overlay");
    cv::Mat outputOverlay;
    Require(op.Process(whiteBinary, outputOverlay, error), "FindContoursOp overlay process failed: " + error);
    Require(outputOverlay.type() == CV_8UC3 && outputOverlay.size() == whiteBinary.size(), "overlay output mismatch");

    // 2. 纯黑画布模式
    Require(op.SetParameter("canvasMode", 1), "failed to set canvasMode black canvas");
    cv::Mat outputBlack;
    Require(op.Process(whiteBinary, outputBlack, error), "FindContoursOp black canvas process failed: " + error);
    Require(outputBlack.type() == CV_8UC3 && outputBlack.size() == whiteBinary.size(), "black canvas output mismatch");

    // 3. 纯白画布模式
    Require(op.SetParameter("canvasMode", 2), "failed to set canvasMode white canvas");
    cv::Mat outputWhite;
    Require(op.Process(whiteBinary, outputWhite, error), "FindContoursOp white canvas process failed: " + error);
    Require(outputWhite.type() == CV_8UC3 && outputWhite.size() == whiteBinary.size(), "white canvas output mismatch");

    // 验证代码生成
    std::string cppCode = op.GenerateCppCode("srcMat", "dstMat");
    Require(cppCode.find("lineThickness") != std::string::npos, "Cpp code missing lineThickness");
    std::string pyCode = op.GeneratePythonCode("src_mat", "dst_mat");
    Require(pyCode.find("line_thickness") != std::string::npos, "Python code missing line_thickness");
}

void TestAppSettingsPathPersistence()
{
    QTemporaryDir tempDir;
    Require(tempDir.isValid(), "failed to create temporary dir for settings test");
    const QString fakeFilePath = tempDir.filePath("test_sample_image.png");

    // 1. 设置文件路径，应自动提取目录
    AppSettings::SetLastDirectory(AppSettings::KeyImageDir, fakeFilePath);
    QString retrievedDir = AppSettings::GetLastDirectory(AppSettings::KeyImageDir);
    Require(!retrievedDir.isEmpty(), "AppSettings returned empty directory");
    Require(QDir(retrievedDir).absolutePath() == QDir(tempDir.path()).absolutePath(),
            "AppSettings did not store expected parent directory");

    // 2. 获取默认拼接路径
    QString defaultFilePath = AppSettings::GetDefaultFilePath(AppSettings::KeyImageDir, "result.png");
    Require(defaultFilePath.endsWith("result.png"), "AppSettings GetDefaultFilePath returned unexpected filename");
}

void TestPipelineBulkEnableDisable()
{
    PipelineManager pipeline;
    pipeline.SetSourceImage(cv::Mat(50, 50, CV_8UC1, cv::Scalar(128)));

    auto op1 = std::make_unique<GaussianBlurOp>();
    auto op2 = std::make_unique<NormalizeOp>();
    pipeline.AddStep(std::move(op1));
    pipeline.AddStep(std::move(op2));
    Require(pipeline.GetStepCount() == 2, "pipeline step count mismatch");

    // 一键取消全选/全部禁用
    pipeline.SetAllStepsEnabled(false);
    Require(!pipeline.GetStep(0)->IsEnabled(), "step 0 should be disabled");
    Require(!pipeline.GetStep(1)->IsEnabled(), "step 1 should be disabled");

    // 一键全选/全部启用
    pipeline.SetAllStepsEnabled(true);
    Require(pipeline.GetStep(0)->IsEnabled(), "step 0 should be enabled");
    Require(pipeline.GetStep(1)->IsEnabled(), "step 1 should be enabled");
}

void TestInteractiveMaskMultipleShapes()
{
    cv::Mat input(120, 120, CV_8UC3, cv::Scalar(50, 50, 50));
    std::string error;

    // 1. 测试圆环 (Ring)
    InteractiveMaskOp ringOp;
    Require(ringOp.SetParameter("shape", static_cast<int>(MaskShape::Ring)), "failed to set shape to Ring");
    Require(ringOp.SetParameter("roiX", 20), "failed to set roiX");
    Require(ringOp.SetParameter("roiY", 20), "failed to set roiY");
    Require(ringOp.SetParameter("roiW", 80), "failed to set roiW");
    Require(ringOp.SetParameter("roiH", 80), "failed to set roiH");
    Require(ringOp.SetParameter("innerRatio", 50), "failed to set innerRatio");
    Require(ringOp.SetParameter("action", static_cast<int>(MaskAction::OutputMaskOnly)), "failed to set action OutputMaskOnly");

    cv::Mat ringMask;
    Require(ringOp.Process(input, ringMask, error), "Ring mask generation failed: " + error);
    Require(!ringMask.empty() && ringMask.size() == input.size(), "Ring mask size mismatch");

    // 2. 测试正六边形 (Regular Polygon 6 sides)
    InteractiveMaskOp polyOp;
    Require(polyOp.SetParameter("shape", static_cast<int>(MaskShape::RegularPolygon)), "failed to set shape to Polygon");
    Require(polyOp.SetParameter("polySides", 6), "failed to set polySides to 6");
    Require(polyOp.SetParameter("roiAngle", 30), "failed to set roiAngle to 30");

    cv::Mat polyMask;
    Require(polyOp.Process(input, polyMask, error), "Polygon mask generation failed: " + error);
    Require(!polyMask.empty() && polyMask.size() == input.size(), "Polygon mask size mismatch");

    // 3. 测试旋转矩形 (Rotated Rectangle)
    InteractiveMaskOp rotOp;
    Require(rotOp.SetParameter("shape", static_cast<int>(MaskShape::RotatedRect)), "failed to set shape to RotatedRect");
    Require(rotOp.SetParameter("roiAngle", 45), "failed to set roiAngle to 45");

    cv::Mat rotMask;
    Require(rotOp.Process(input, rotMask, error), "Rotated rect mask generation failed: " + error);
    Require(!rotMask.empty() && rotMask.size() == input.size(), "Rotated rect mask size mismatch");
}

void TestBranchPipelineAndDualImageArithmetic()
{
    std::string error;
    cv::Mat srcImg(100, 100, CV_8UC3, cv::Scalar(50, 50, 50));
    // 在中心画一个亮色方块
    cv::rectangle(srcImg, cv::Rect(30, 30, 40, 40), cv::Scalar(200, 200, 200), -1);

    PipelineManager pipeline;
    pipeline.SetSourceImage(srcImg);

    // 1. 在主流水线添加灰度化算子
    auto grayOp = OpRegistry::Instance().Create("CvtColor");
    Require(grayOp != nullptr, "failed to create CvtColor operator");
    Require(grayOp->SetParameter("code", 0), "failed to set code to BGR2GRAY");
    pipeline.AddStep(std::move(grayOp));

    // 2. 一键创建新分支 "分支 1"
    int b1Idx = pipeline.CreateBranch("分支 1");
    Require(b1Idx == 1, "created branch index mismatch");
    Require(pipeline.GetBranchCount() == 2, "branch count mismatch");

    // 3. 在 "分支 1" 中添加 Canny 边缘检测
    auto cannyOp = OpRegistry::Instance().Create("Canny");
    Require(cannyOp != nullptr, "failed to create Canny operator");
    pipeline.AddStep(std::move(cannyOp));

    // 4. 切换回主流水线 (Branch 0)
    pipeline.SetActiveBranchIndex(0);
    Require(pipeline.GetActiveBranchIndex() == 0, "failed to switch back to Main branch");

    // 5. 在主流水线添加双图复合算子 (合并目标选 分支 1，模式选 AbsDiff 差分)
    auto blendOp = OpRegistry::Instance().Create("BlendWithSource");
    Require(blendOp != nullptr, "failed to create BlendWithSource operator");
    Require(blendOp->SetParameter("secondSource", 1), "failed to set secondSource to Branch 1"); // 1: 分支 1
    Require(blendOp->SetParameter("opMode", 1), "failed to set opMode to AbsDiff"); // 1: AbsDiff
    pipeline.AddStep(std::move(blendOp));

    // 6. 执行整个多分支流水线
    Require(pipeline.Execute(true), "multi-branch pipeline execution failed");

    cv::Mat mainFinal = pipeline.GetFinalOutput();
    Require(!mainFinal.empty(), "main pipeline output is empty");
    Require(mainFinal.size() == srcImg.size(), "main pipeline output size mismatch");

    cv::Mat b1Final = pipeline.GetBranchFinalOutput(1);
    Require(!b1Final.empty(), "branch 1 output is empty");

    // 7. 测试分支流程修改时，主流水线的复合结果自动级联刷新
    cv::Mat oldMainOut = mainFinal.clone();
    // 切换到分支 1 并禁用 Canny
    pipeline.SetActiveBranchIndex(1);
    PipelineStep* b1CannyStep = pipeline.GetStep(0);
    Require(b1CannyStep != nullptr, "b1 canny step is null");
    b1CannyStep->SetEnabled(false);
    pipeline.MarkDirtyFrom(0);
    Require(pipeline.Execute(), "pipeline execute failed after branch modification");

    // 切换回主流水线验证结果是否已经刷新（不再等于旧复合图）
    pipeline.SetActiveBranchIndex(0);
    cv::Mat newMainOut = pipeline.GetFinalOutput();
    Require(!newMainOut.empty(), "new main output is empty");
    cv::Mat diff;
    cv::absdiff(oldMainOut, newMainOut, diff);
    Require(cv::countNonZero(diff.reshape(1)) > 0, "main pipeline failed to cascade update when branch 1 was modified");

    // 8. 测试一键全选与全部取消切换
    pipeline.SetActiveBranchIndex(1);
    Require(!pipeline.AreAllStepsEnabled(), "branch 1 has a disabled step");
    pipeline.SetAllStepsEnabled(true);
    Require(pipeline.AreAllStepsEnabled(), "branch 1 steps should be re-enabled");

    // 9. 测试多分支工程持久化与导入
    QTemporaryDir tempDir;
    QString projFile = tempDir.filePath("branch_project.json");
    QString saveErr;
    Require(ProjectManager::SaveProject(pipeline, projFile, saveErr), "SaveProject failed: " + saveErr.toStdString());

    PipelineManager reloadedPipeline;
    reloadedPipeline.SetSourceImage(srcImg);
    QString loadErr;
    Require(ProjectManager::LoadProject(reloadedPipeline, projFile, loadErr), "LoadProject failed: " + loadErr.toStdString());
    Require(reloadedPipeline.GetBranchCount() == 2, "reloaded branch count mismatch");
    Require(reloadedPipeline.GetBranchName(1) == "分支 1", "reloaded branch name mismatch");

    // 9. 验证 C++ 与 Python 代码生成包含分支信息
    CppCodeGenerator cppGen;
    std::string cppCode = cppGen.Generate(pipeline, "test.png");
    Require(cppCode.find("branch_1") != std::string::npos, "C++ code missing branch_1");
    Require(cppCode.find("main_pipeline_out") != std::string::npos, "C++ code missing main_pipeline_out");

    PythonCodeGenerator pyGen;
    std::string pyCode = pyGen.Generate(pipeline, "test.png");
    Require(pyCode.find("branch_1") != std::string::npos, "Python code missing branch_1");
    Require(pyCode.find("main_pipeline_out") != std::string::npos, "Python code missing main_pipeline_out");
}

void TestOperatorMetadataAndValidation()
{
    OperatorMetadata meta = OpRegistry::Instance().GetOperatorMetadata("GaussianBlur");
    Require(!meta.Name.empty(), "expected GaussianBlur metadata");
    Require(meta.SupportsMultiThread, "expected multi-thread support flag");
    Require(!meta.Parameters.empty(), "expected GaussianBlur parameters");

    QJsonArray metaJson = OpRegistry::Instance().ExportAllMetadataJson();
    Require(metaJson.size() >= 60, "expected at least 60 exported operator metadata items");

    // 校验合法流水线
    PipelineManager pipeline;
    auto cvt = OpRegistry::Instance().Create("CvtColor");
    auto blur = OpRegistry::Instance().Create("GaussianBlur");
    auto canny = OpRegistry::Instance().Create("Canny");
    pipeline.AddStep(std::move(cvt));
    pipeline.AddStep(std::move(blur));
    pipeline.AddStep(std::move(canny));

    cv::Mat colorImg(100, 100, CV_8UC3, cv::Scalar(128, 128, 128));
    auto report = PipelineValidator::Validate(pipeline, colorImg);
    Require(report.IsValid, "expected valid pipeline report");

    // 校验偶数核大小等参数违背
    PipelineManager invalidPipeline;
    auto badBlur = OpRegistry::Instance().Create("GaussianBlur");
    auto* param = badBlur->FindParameter("ksize");
    if (param)
    {
        param->Value = 4; // 偶数核大小非法
    }
    invalidPipeline.AddStep(std::move(badBlur));
    auto badReport = PipelineValidator::Validate(invalidPipeline, colorImg);
    Require(!badReport.IsValid, "expected invalid pipeline report for even kernel size");
    Require(badReport.ErrorCount > 0, "expected error count > 0");
}

void TestObjectCounter()
{
    // 生成 12 个独立瓶盖/零件靶标演示图
    cv::Mat img(400, 500, CV_8UC3, cv::Scalar(20, 20, 20));
    for (int r = 0; r < 3; ++r)
    {
        for (int c = 0; c < 4; ++c)
        {
            cv::Point center(60 + c * 110, 60 + r * 110);
            cv::circle(img, center, 32, cv::Scalar(240, 240, 240), -1);
            cv::circle(img, center, 20, cv::Scalar(160, 160, 160), -1);
        }
    }

    ObjectCountConfig cfg;
    cfg.Method = "ConnectedComponents";
    cfg.ThresholdMethod = "Otsu";
    cfg.MinArea = 50.0;
    cfg.MaxArea = 500000.0;
    cfg.TargetClass = "bottle_cap";

    DetectionResult result;
    std::string err;
    Require(ObjectCounter::Execute(img, cfg, result, err), "ObjectCounter failed: " + err);
    Require(result.ObjectCount == 12, "expected exactly 12 detected objects, got: " + std::to_string(result.ObjectCount));
    Require(result.Objects.size() == 12, "objects vector size mismatch");
    Require(!result.Visualization.empty(), "expected non-empty visualization");

    // 规则评估: expectedCount == 12 -> PASS
    QJsonArray passRules;
    QJsonObject r1;
    r1["name"] = "满数12个检验";
    r1["ruleType"] = "count";
    r1["operator"] = "==";
    r1["expectedCount"] = 12;
    passRules.append(r1);

    InspectionDecision passDecision = InspectionRuleEngine::Evaluate(result, passRules);
    Require(passDecision.IsOK(), "expected inspection pass for 12 objects");
    Require(passDecision.Status == InspectionStatus::Pass, "status should be Pass");

    // 规则评估: expectedCount == 10 -> FAIL / NG
    QJsonArray failRules;
    QJsonObject r2;
    r2["name"] = "满数10个检验";
    r2["ruleType"] = "count";
    r2["operator"] = "==";
    r2["expectedCount"] = 10;
    failRules.append(r2);

    InspectionDecision failDecision = InspectionRuleEngine::Evaluate(result, failRules);
    Require(!failDecision.IsOK(), "expected inspection fail for mismatching count");
    Require(failDecision.Status == InspectionStatus::Fail, "status should be Fail");
    Require(!failDecision.Reasons.empty(), "reasons should not be empty");
}

void TestDefectDetector()
{
    // 生成金属工件表面与缺陷模拟图 (底色灰度 140)
    // 包含 1 处长划痕与 2 处凹坑
    cv::Mat workpiece(300, 400, CV_8UC3, cv::Scalar(140, 140, 140));
    // 细长暗色划痕
    cv::line(workpiece, cv::Point(50, 50), cv::Point(180, 70), cv::Scalar(30, 30, 30), 2);
    // 暗色凹坑
    cv::circle(workpiece, cv::Point(280, 120), 8, cv::Scalar(25, 25, 25), -1);
    // 亮色凹坑/反光点
    cv::circle(workpiece, cv::Point(150, 220), 7, cv::Scalar(250, 250, 250), -1);

    DefectDetectConfig cfg;
    cfg.Method = "BackgroundSubtraction";
    cfg.BackgroundBlurKernel = 31;
    cfg.DiffThreshold = 25;
    cfg.MinDefectArea = 10.0;
    cfg.MinDefectLength = 4.0;

    DetectionResult result;
    std::string err;
    Require(DefectDetector::Execute(workpiece, cfg, result, err), "DefectDetector failed: " + err);
    Require(result.DefectCount >= 3, "expected at least 3 defects found, got: " + std::to_string(result.DefectCount));

    bool foundScratch = false;
    bool foundPit = false;
    for (const auto& d : result.Defects)
    {
        if (d.DefectType == "scratch")
        {
            foundScratch = true;
        }
        else if (d.DefectType == "pit")
        {
            foundPit = true;
        }
    }
    Require(foundScratch, "expected scratch defect to be identified");
    Require(foundPit, "expected pit defect to be identified");

    // 业务规则判定: 零划痕限制
    QJsonArray rules;
    QJsonObject r1;
    r1["name"] = "零划痕限制";
    r1["ruleType"] = "defect";
    r1["defectClass"] = "scratch";
    r1["maxCount"] = 0;
    rules.append(r1);

    InspectionDecision decision = InspectionRuleEngine::Evaluate(result, rules);
    Require(!decision.IsOK(), "expected fail on scratch detected");
    Require(decision.Status == InspectionStatus::Fail, "decision status should be Fail");
}

void TestGeometryMeasurement()
{
    cv::Mat canvas(300, 300, CV_8UC3, cv::Scalar(0, 0, 0));
    // 绘制清晰实心白色圆 (半径 40，直径 80)
    cv::circle(canvas, cv::Point(150, 150), 40, cv::Scalar(255, 255, 255), -1);

    MeasurementConfig cfg;
    cfg.Mode = "FindCircles";
    cfg.MinRadius = 20.0;
    cfg.MaxRadius = 60.0;
    cfg.PixelToMmRatio = 0.5; // 0.5 mm/px -> 直径 80 px = 40 mm

    DetectionResult result;
    std::string err;
    Require(GeometryMeasurement::Execute(canvas, cfg, result, err), "GeometryMeasurement failed: " + err);
    Require(result.Measurements.contains("Circle_1"), "expected Circle_1 in measurements");
    double dMm = result.Measurements["Circle_1"].toObject()["diameterMm"].toDouble();
    Require(std::abs(dMm - 40.0) < 5.0, "circle diameter measurement out of range");
}

void TestProjectManagerV2WithTasks()
{
    cv::Mat dummy(100, 100, CV_8UC3, cv::Scalar(100, 100, 100));
    PipelineManager pipeline;
    pipeline.SetSourceImage(dummy);
    pipeline.AddStep(OpRegistry::Instance().Create("GaussianBlur"));

    DetectionTaskManager taskManager;
    taskManager.Clear();
    taskManager.AddTask(DetectionTaskManager::CreateDefaultCountTask(24));
    taskManager.AddTask(DetectionTaskManager::CreateDefaultDefectTask());

    QTemporaryDir tempDir;
    QString projPath = tempDir.filePath("v2_project.json");
    QString saveErr;
    Require(ProjectManager::SaveProject(pipeline, &taskManager, projPath, saveErr), "SaveProject V2 failed: " + saveErr.toStdString());

    PipelineManager reloadedPipeline;
    DetectionTaskManager reloadedTaskManager;
    reloadedTaskManager.Clear();
    QString loadErr;
    Require(ProjectManager::LoadProject(reloadedPipeline, &reloadedTaskManager, projPath, loadErr), "LoadProject V2 failed: " + loadErr.toStdString());
    Require(reloadedTaskManager.GetTaskCount() == 2, "expected 2 loaded detection tasks");
    Require(reloadedTaskManager.GetTask(0)->Type == DetectionTaskType::ObjectCounting, "task 0 should be ObjectCounting");
    Require(reloadedTaskManager.GetTask(1)->Type == DetectionTaskType::DefectDetection, "task 1 should be DefectDetection");
}

void TestAiResponseValidator()
{
    // 1. 验证目标计数任务 JSON 解析与参数自愈
    QString validAiCountingJson = R"(
    Here is the recommended configuration:
    ```json
    {
      "taskType": "ObjectCounting",
      "name": "药片计数检测",
      "configuration": {
        "method": "ConnectedComponents",
        "thresholdMethod": "Otsu",
        "morphKernelSize": 4,
        "minArea": 30.0
      },
      "rules": [
        {
          "name": "数量要求24个",
          "ruleType": "count",
          "operator": "==",
          "expectedCount": 24
        }
      ]
    }
    ```
    )";

    ValidatedAiPlan plan = AiResponseValidator::ValidateAndParse(validAiCountingJson);
    Require(plan.IsValid, "expected valid AI plan");
    Require(plan.HasDetectionTask, "expected detection task");
    Require(plan.Task.Name == "药片计数检测", "task name mismatch");
    Require(plan.Task.Configuration["morphKernelSize"].toInt() == 5, "kernel size should be adjusted to odd");

    // 2. 验证 pipeline 节点与合法算子提取
    QString validPipelineJson = R"(
    基于您的工业需求，建议使用如下预处理流水线：
    ```json
    {
      "pipeline": [
        {"name": "GaussianBlur", "parameters": {"ksize": 5}},
        {"name": "Canny", "parameters": {"threshold1": 50, "threshold2": 150}}
      ]
    }
    ```
    )";
    ValidatedAiPlan pipePlan = AiResponseValidator::ValidateAndParse(validPipelineJson);
    Require(pipePlan.IsValid, "expected valid pipeline plan");
    Require(pipePlan.HasPipeline, "expected pipeline steps to be detected from 'pipeline' key");
    Require(pipePlan.PipelineSteps.size() == 2, "expected 2 pipeline steps");

    // 3. 验证未知算子拦截
    QString hallucinatedPipeline = R"(
    ```json
    {
      "pipeline": [
        {"name": "NonExistentSuperAiFilter", "parameters": {}}
      ]
    }
    ```
    )";
    ValidatedAiPlan badPlan = AiResponseValidator::ValidateAndParse(hallucinatedPipeline);
    Require(!badPlan.HasPipeline, "hallucinated operator should not produce valid pipeline");

    // 4. 验证自然语言未带 JSON 代码块时的文本算子扫描智能兜底
    QString conversationalAiResponse =
        "针对您的工件检测需求，我建议先使用高斯滤波 (GaussianBlur) 平滑噪点，然后使用二值化 (Threshold) 分割前景，最后通过边缘检测 (Canny) 提取轮廓。";
    ValidatedAiPlan textPlan = AiResponseValidator::ValidateAndParse(conversationalAiResponse);
    Require(textPlan.IsValid, "conversational plan should be valid");
    Require(textPlan.HasPipeline, "fallback scanner should extract pipeline from natural language text");
    Require(textPlan.PipelineSteps.size() >= 2, "fallback scanner should extract multiple operators");
}

void TestLiveAiProviderAndModelsFetch()
{
    QString baseUrl = "https://api.tokenskingdom.com/v1";
    QString apiKey = qEnvironmentVariable("VISIONSTUDIO_TEST_API_KEY");
    if (apiKey.isEmpty())
    {
        std::cout << "[INFO] VISIONSTUDIO_TEST_API_KEY 未设置，跳过在线模型实时拉取测试 (正常行为)" << std::endl;
        return;
    }

    OpenAiCompatibleProvider provider(baseUrl, apiKey);

    QEventLoop loop;
    bool reqSuccess = false;
    QStringList modelsList;
    QString reqError;

    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);

    provider.FetchModelsAsync([&](bool success, const QStringList& models, const QString& error) {
        reqSuccess = success;
        modelsList = models;
        reqError = error;
        loop.quit();
    });

    timer.start(15000);
    loop.exec();

    Require(reqSuccess, "Live API model fetch failed: " + reqError.toStdString());
    Require(!modelsList.isEmpty(), "models list should not be empty");
    std::cout << "Live AI models auto-fetched (" << modelsList.size() << " models available): ";
    for (int i = 0; i < std::min(5, (int)modelsList.size()); ++i)
    {
        std::cout << modelsList[i].toStdString() << " ";
    }
    std::cout << std::endl;
}

void TestAiProviderProfilesManager()
{
    AiConfigManager& cfg = AiConfigManager::Instance();
    auto profiles = cfg.GetProfiles();
    Require(!profiles.empty(), "Profiles should not be empty by default");

    // 验证默认包含 TokensKingdom 和 DeepSeek 等
    bool hasTk = false;
    for (const auto& p : profiles)
    {
        if (p.id == "tokenskingdom")
        {
            hasTk = true;
            Require(!p.baseUrl.isEmpty(), "TokensKingdom baseUrl should not be empty");
        }
    }
    Require(hasTk, "Default profiles should contain tokenskingdom");

    // 测试添加临时 Profile
    AiProviderProfile customProf;
    customProf.id = "test_custom_provider";
    customProf.name = "Unit Test Provider";
    customProf.type = AiProviderType::Custom;
    customProf.baseUrl = "https://custom.api.test/v1";
    customProf.apiKey = "test_key_123";
    customProf.selectedModel = "custom-vision-v1";
    customProf.cachedModels = { "custom-vision-v1", "custom-fast" };

    cfg.AddOrUpdateProfile(customProf);

    AiProviderProfile queried;
    bool found = cfg.GetProfile("test_custom_provider", queried);
    Require(found, "Custom profile should be found after AddOrUpdateProfile");
    Require(queried.name == "Unit Test Provider", "Profile name match");

    // 测试切换激活服务商
    cfg.SetActiveProfileId("test_custom_provider");
    Require(cfg.GetActiveProfileId() == "test_custom_provider", "Active profile id match");
    Require(cfg.GetBaseUrl() == "https://custom.api.test/v1", "Compatible GetBaseUrl match");
    Require(cfg.GetApiKey() == "test_key_123", "Compatible GetApiKey match");

    // 恢复激活并清理
    cfg.SetActiveProfileId("tokenskingdom");
    cfg.DeleteProfile("test_custom_provider");
    Require(!cfg.GetProfile("test_custom_provider", queried), "Deleted profile should not exist");
}

void TestAiThinkingProcessExtraction()
{
    QString aiResponseWithThink =
        "<think>\n"
        "1. 接收到瓶盖目标计数需求。\n"
        "2. 分析图像：暗色背景，白色圆形工件。\n"
        "3. 推荐使用高斯滤波去噪 -> OTSU二值化 -> 轮廓分析提取圆形。\n"
        "</think>\n"
        "### 瓶盖计数方案概述\n"
        "本方案采用经典的形态学与几何轮廓计数流程。\n"
        "```json\n"
        "{\n"
        "  \"taskType\": \"ObjectCounting\",\n"
        "  \"name\": \"瓶盖自动计数任务\",\n"
        "  \"configuration\": {\n"
        "    \"kernelSize\": 5,\n"
        "    \"minArea\": 50.0,\n"
        "    \"maxArea\": 50000.0\n"
        "  },\n"
        "  \"rules\": [\n"
        "    {\n"
        "      \"metric\": \"count\",\n"
        "      \"condition\": \"range\",\n"
        "      \"minVal\": 10,\n"
        "      \"maxVal\": 15\n"
        "    }\n"
        "  ]\n"
        "}\n"
        "```";

    ValidatedAiPlan plan = AiResponseValidator::ValidateAndParse(aiResponseWithThink);
    Require(plan.IsValid, "Plan should be valid");
    Require(plan.HasDetectionTask, "Plan should contain detection task");
    Require(!plan.ThinkingProcess.isEmpty(), "Thinking process should be extracted");
    Require(plan.ThinkingProcess.contains("接收到瓶盖目标计数需求"), "Thinking process should contain thoughts");
    Require(!plan.AnalysisMarkdown.contains("<think>"), "Markdown should not contain raw think tag");
    Require(plan.AnalysisMarkdown.contains("瓶盖计数方案概述"), "Markdown should contain solution body");
}

void TestLiveAiConnectivityAndLatency()
{
    QString baseUrl = "https://api.tokenskingdom.com/v1";
    QString apiKey = qEnvironmentVariable("VISIONSTUDIO_TEST_API_KEY");
    if (apiKey.isEmpty())
    {
        std::cout << "[INFO] VISIONSTUDIO_TEST_API_KEY 未设置，跳过在线连通性与测速测试 (正常行为)" << std::endl;
        return;
    }

    OpenAiCompatibleProvider provider(baseUrl, apiKey);

    QEventLoop loop;
    bool reqSuccess = false;
    qint64 latencyMs = -1;
    QStringList modelsList;
    QString reqError;

    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);

    provider.TestConnectivityAsync([&](bool success, qint64 lat, const QStringList& models, const QString& error) {
        reqSuccess = success;
        latencyMs = lat;
        modelsList = models;
        reqError = error;
        loop.quit();
    });

    timer.start(15000);
    loop.exec();

    Require(reqSuccess, "Live API connectivity test failed: " + reqError.toStdString());
    Require(latencyMs > 0, "Latency should be positive");
    Require(!modelsList.isEmpty(), "Models should be populated");
    std::cout << "Live AI latency measured: " << latencyMs << " ms (" << modelsList.size() << " models verified)" << std::endl;
}

void TestFlowGraphDagAndConditionalBranch()
{
    FlowNodeRegistry::Instance().RegisterAllBuiltinNodes();

    FlowGraph graph;
    std::string idSrc = graph.AddNode(FlowNodeRegistry::Instance().Create("ImageSource"), QPointF(0, 0));
    std::string idLoc = graph.AddNode(FlowNodeRegistry::Instance().Create("TemplateLocate"), QPointF(200, 0));
    std::string idCond = graph.AddNode(FlowNodeRegistry::Instance().Create("ConditionBranch"), QPointF(400, 0));
    std::string idTrueBlur = graph.AddNode(FlowNodeRegistry::Instance().Create("GaussianBlur"), QPointF(600, -80));
    std::string idFalseInv = graph.AddNode(FlowNodeRegistry::Instance().Create("Invert"), QPointF(600, 80));

    std::string err;
    // 校验端口类型不匹配必须被拒绝
    Require(graph.AddEdge(idLoc, "fixture", idCond, "in", err).empty(), "type mismatch FixturePose->Image was accepted");
    // 正常连线
    Require(!graph.AddEdge(idSrc, "out", idLoc, "in", err).empty(), "failed valid edge ImageSource->TemplateLocate");
    Require(!graph.AddEdge(idLoc, "found", idCond, "condition", err).empty(), "failed valid edge found->condition");
    Require(!graph.AddEdge(idSrc, "out", idCond, "in", err).empty(), "failed valid edge src->cond");
    Require(!graph.AddEdge(idCond, "trueOut", idTrueBlur, "in", err).empty(), "failed trueOut edge");
    Require(!graph.AddEdge(idCond, "falseOut", idFalseInv, "in", err).empty(), "failed falseOut edge");
    // 校验成环连线必须被拒绝
    Require(graph.AddEdge(idTrueBlur, "out", idSrc, "out", err).empty(), "invalid cycle or port was accepted");

    std::vector<std::string> order;
    Require(graph.TopologicalSort(order, err), "topological sort failed: " + err);
    Require(order.size() == 5, "unexpected topological node count");

    // 构造一个条件为 false 的图，验证 trueOut 分支自动跳过
    cv::Mat refImg = cv::Mat::zeros(200, 200, CV_8UC1);
    cv::rectangle(refImg, cv::Rect(60, 60, 40, 40), cv::Scalar(220), -1);
    cv::circle(refImg, cv::Point(80, 80), 8, cv::Scalar(40), -1);

    auto* locNode = graph.FindNode(idLoc)->Node.get();
    locNode->SetParameter("tplX", 60);
    locNode->SetParameter("tplY", 60);
    locNode->SetParameter("tplW", 40);
    locNode->SetParameter("tplH", 40);
    locNode->SetParameter("minScore", 0.85);
    Require(locNode->TeachFromImage(refImg, err), "template teach failed: " + err);

    // 传入纯黑图 -> 定位失败 -> cond=false -> trueBlur 必须被跳过，falseInv 必须执行
    cv::Mat blankImg = cv::Mat::zeros(200, 200, CV_8UC1);
    Require(graph.Execute(blankImg, true), "flow graph execution failed on blank image");
    Require(graph.FindNode(idTrueBlur)->LastOutput.Verdict == NodeVerdictStatus::Skipped,
            "inactive True branch node was not skipped");
    Require(graph.FindNode(idFalseInv)->LastExecuted,
            "active False branch node was not executed");
}

void TestFixtureRoiFollowAndFlowDrivenInspection()
{
    FlowNodeRegistry::Instance().RegisterAllBuiltinNodes();

    // 基准示教图：定位标志在 (80, 80)，待检圆点在 (190, 90)，偏移 (+110, +10)
    cv::Mat refImg = cv::Mat::zeros(320, 360, CV_8UC1);
    cv::rectangle(refImg, cv::Rect(60, 60, 40, 40), cv::Scalar(230), -1);
    cv::circle(refImg, cv::Point(80, 80), 10, cv::Scalar(30), -1);
    cv::circle(refImg, cv::Point(190, 90), 14, cv::Scalar(240), -1);

    FlowGraph graph;
    std::string idSrc = graph.AddNode(FlowNodeRegistry::Instance().Create("ImageSource"), QPointF(0, 0));
    std::string idLoc = graph.AddNode(FlowNodeRegistry::Instance().Create("TemplateLocate"), QPointF(200, 0));
    std::string idBlob = graph.AddNode(FlowNodeRegistry::Instance().Create("BlobInspection"), QPointF(420, 0));
    std::string idVerdict = graph.AddNode(FlowNodeRegistry::Instance().Create("FinalVerdict"), QPointF(640, 0));

    auto* locNode = graph.FindNode(idLoc)->Node.get();
    locNode->SetParameter("tplX", 60);
    locNode->SetParameter("tplY", 60);
    locNode->SetParameter("tplW", 40);
    locNode->SetParameter("tplH", 40);
    locNode->SetParameter("minScore", 0.70);
    std::string err;
    Require(locNode->TeachFromImage(refImg, err), "fixture teach failed: " + err);

    RoiRegion inspRoi;
    inspRoi.Id = "r1";
    inspRoi.Name = "焊点识别ROI";
    inspRoi.Role = RoiRole::Inspection;
    inspRoi.Shape = RoiShapeType::Rectangle;
    inspRoi.Center = cv::Point2d(190.0, 90.0);
    inspRoi.Width = 50.0;
    inspRoi.Height = 50.0;
    inspRoi.BindToFixture = true;

    auto* blobNode = graph.FindNode(idBlob)->Node.get();
    blobNode->SetRois({ inspRoi });
    blobNode->SetParameter("expectedMinCount", 1);
    blobNode->SetParameter("expectedMaxCount", 1);

    Require(!graph.AddEdge(idSrc, "out", idLoc, "in", err).empty(), err);
    Require(!graph.AddEdge(idSrc, "out", idBlob, "in", err).empty(), err);
    Require(!graph.AddEdge(idLoc, "fixture", idBlob, "fixture", err).empty(), err);
    Require(!graph.AddEdge(idBlob, "out", idVerdict, "in", err).empty(), err);
    Require(!graph.AddEdge(idBlob, "passed", idVerdict, "judge1", err).empty(), err);
    Require(!graph.AddEdge(idBlob, "detections", idVerdict, "detections", err).empty(), err);

    // 构造整体向右下方平移 (+45, +55) 的测试图像
    cv::Mat testImg = cv::Mat::zeros(320, 360, CV_8UC1);
    cv::rectangle(testImg, cv::Rect(105, 115, 40, 40), cv::Scalar(230), -1);
    cv::circle(testImg, cv::Point(125, 135), 10, cv::Scalar(30), -1);
    cv::circle(testImg, cv::Point(235, 145), 14, cv::Scalar(240), -1);

    DetectionResult detResult;
    InspectionDecision decision;
    Require(DetectionExecutor::ExecuteFlowGraph(testImg, graph, nullptr, detResult, decision, err),
            "ExecuteFlowGraph failed: " + err);
    Require(decision.IsOK(), "Expected shifted workpiece to PASS via fixture ROI tracking");
    Require(detResult.ObjectCount == 1, "Expected 1 blob inside tracked inspection ROI");

    // 构造缺失目标的 NG 图像
    cv::Mat ngImg = cv::Mat::zeros(320, 360, CV_8UC1);
    cv::rectangle(ngImg, cv::Rect(105, 115, 40, 40), cv::Scalar(230), -1);
    cv::circle(ngImg, cv::Point(125, 135), 10, cv::Scalar(30), -1);
    Require(DetectionExecutor::ExecuteFlowGraph(ngImg, graph, nullptr, detResult, decision, err),
            "ExecuteFlowGraph failed on NG image: " + err);
    Require(!decision.IsOK(), "Expected missing target to FAIL (NG)");
    Require(detResult.ObjectCount == 0, "Expected 0 blobs on NG image");

    // 验证 V3.0 工程保存与加载以及代码生成
    QTemporaryDir tempDir;
    Require(tempDir.isValid(), "temp dir invalid");
    QString projPath = tempDir.filePath("v3_flow.vsproj");
    QString qErr;
    Require(ProjectManager::SaveProject(graph, nullptr, projPath, qErr), "V3 save failed: " + qErr.toStdString());

    FlowGraph loadedGraph;
    Require(ProjectManager::LoadProject(loadedGraph, nullptr, projPath, qErr), "V3 load failed: " + qErr.toStdString());
    Require(loadedGraph.GetNodeCount() == 4, "V3 loaded node count mismatch");
    Require(DetectionExecutor::ExecuteFlowGraph(testImg, loadedGraph, nullptr, detResult, decision, err),
            "loaded V3 graph execution failed: " + err);
    Require(decision.IsOK(), "loaded V3 graph should still PASS on shifted image with persisted teach template");

    CppCodeGenerator cppGen;
    PythonCodeGenerator pyGen;
    Require(cppGen.GenerateFlow(loadedGraph, "sample.jpg").find("TemplateLocate") != std::string::npos ||
            cppGen.GenerateFlow(loadedGraph, "sample.jpg").find("cv::Mat") != std::string::npos,
            "CppCodeGenerator::GenerateFlow output invalid");
    Require(pyGen.GenerateFlow(loadedGraph, "sample.jpg").find("def process_flow") != std::string::npos,
            "PythonCodeGenerator::GenerateFlow output invalid");
}

void TestImageSourceExternalFileOverride()
{
    FlowNodeRegistry::Instance().RegisterAllBuiltinNodes();

    QTemporaryDir tempDir;
    Require(tempDir.isValid(), "failed to create temp dir for image source test");
    const QString extPath = tempDir.filePath("external_source.png");
    const cv::Mat extImg(90, 130, CV_8UC3, cv::Scalar(10, 200, 30));
    std::string ioErr;
    Require(ImageIoUtils::WriteImage(extPath.toUtf8().constData(), extImg, ioErr),
            "failed to write external source image: " + ioErr);

    const cv::Mat baseImg(50, 60, CV_8UC3, cv::Scalar(200, 20, 20));
    FlowGraph graph;
    std::string idSrc = graph.AddNode(FlowNodeRegistry::Instance().Create("ImageSource"), QPointF(0, 0));
    std::string idBlur = graph.AddNode(FlowNodeRegistry::Instance().Create("GaussianBlur"), QPointF(220, 0));

    std::string err;
    Require(!graph.AddEdge(idSrc, "out", idBlur, "in", err).empty(), err);

    // 1. 仅设置 filePath 应自动激活 useExternalFile 并同步 EffectiveSourceImage 与下游尺寸
    auto* srcNode = graph.FindNode(idSrc)->Node.get();
    Require(srcNode->SetParameter("filePath", extPath.toStdString()), "failed to set external filePath");
    Require(srcNode->FindParameter("useExternalFile")->GetBool(), "useExternalFile should auto-enable when filePath is set");
    graph.MarkDirtyFrom(idSrc);
    Require(graph.Execute(baseImg, false), "flow execution with external ImageSource failed");

    const auto& summary = graph.GetLastSummary();
    Require(summary.EffectiveSourceImage.cols == 130 && summary.EffectiveSourceImage.rows == 90,
            "EffectiveSourceImage did not update to external ImageSource dimensions");
    Require(summary.FinalPreviewImage.cols == 130 && summary.FinalPreviewImage.rows == 90,
            "downstream preview image did not follow external ImageSource dimensions");
    Require(PipelineContext::Instance().GetSourceImage().cols == 130,
            "PipelineContext source image did not sync to external ImageSource");

    // 2. 取消勾选 useExternalFile 后应恢复使用基础输入图像 baseImg
    Require(srcNode->SetParameter("useExternalFile", false), "failed to disable useExternalFile");
    graph.MarkDirtyFrom(idSrc);
    Require(graph.Execute(baseImg, false), "flow execution after disabling external ImageSource failed");
    Require(graph.GetLastSummary().EffectiveSourceImage.cols == 60 &&
            graph.GetLastSummary().EffectiveSourceImage.rows == 50,
            "EffectiveSourceImage did not revert to base source image");
}

void TestRoiInverseTransformAndOverlay()
{
    FixturePose pose;
    pose.Valid = true;
    pose.HasReference = true;
    pose.RefCenter = cv::Point2d(200.0, 200.0);
    pose.RefAngleDeg = 0.0;
    pose.RefScale = 1.0;
    pose.Center = cv::Point2d(260.0, 175.0);
    pose.AngleDeg = 28.5;
    pose.Scale = 1.2;

    RoiRegion refRoi;
    refRoi.Id = "roi_1";
    refRoi.Name = "识别 ROI_1";
    refRoi.Role = RoiRole::Inspection;
    refRoi.Shape = RoiShapeType::Rectangle;
    refRoi.BindToFixture = true;
    refRoi.Center = cv::Point2d(310.0, 240.0);
    refRoi.Width = 100.0;
    refRoi.Height = 60.0;

    const RoiRegion dispRoi = FixtureTransformUtils::TransformRoi(refRoi, pose);
    Require(dispRoi.Shape == RoiShapeType::RotatedRect, "rotated fixture should upgrade Rectangle for display");

    const RoiRegion recovered = FixtureTransformUtils::InverseTransformRoi(dispRoi, pose, refRoi.Shape);
    Require(recovered.Shape == RoiShapeType::Rectangle, "InverseTransformRoi should restore original Rectangle shape");
    Require(std::abs(recovered.Center.x - refRoi.Center.x) < 1e-4 &&
            std::abs(recovered.Center.y - refRoi.Center.y) < 1e-4,
            "InverseTransformRoi center mismatch");
    Require(std::abs(recovered.Width - refRoi.Width) < 1e-4 &&
            std::abs(recovered.Height - refRoi.Height) < 1e-4,
            "InverseTransformRoi size mismatch");

    cv::Mat canvas(400, 500, CV_8UC3, cv::Scalar(30, 30, 30));
    FixtureTransformUtils::DrawRoiOverlay(canvas, refRoi, &pose);
    Require(!canvas.empty() && canvas.cols == 500 && canvas.rows == 400,
            "DrawRoiOverlay failed on UTF-8 Chinese ROI name");
}

void TestMorphologyPolarityAndOperatorFixes()
{
    auto& registry = OpRegistry::Instance();

    // 1. Morphology: 亮前景/暗前景极性 + HITMISS 多通道安全 + 代码生成
    cv::Mat whiteObj = cv::Mat::zeros(60, 60, CV_8UC1);
    cv::rectangle(whiteObj, cv::Rect(25, 25, 10, 10), cv::Scalar(255), -1);
    const int whitePixelsBase = cv::countNonZero(whiteObj);

    auto dilateBright = registry.Create("Dilate");
    Require(dilateBright != nullptr, "Dilate should be registered");
    dilateBright->SetParameter("shape", 0);
    dilateBright->SetParameter("ksize", 5);
    dilateBright->SetParameter("iterations", 1);
    dilateBright->SetParameter("polarity", 0);
    cv::Mat dilBrightOut;
    std::string errMsg;
    Require(dilateBright->Process(whiteObj, dilBrightOut, errMsg), "Bright Dilate failed: " + errMsg);
    Require(cv::countNonZero(dilBrightOut) > whitePixelsBase, "Bright Dilate should expand white object");

    auto erodeBright = registry.Create("Erode");
    Require(erodeBright != nullptr, "Erode should be registered");
    erodeBright->SetParameter("shape", 0);
    erodeBright->SetParameter("ksize", 5);
    erodeBright->SetParameter("iterations", 1);
    erodeBright->SetParameter("polarity", 0);
    cv::Mat erodeBrightOut;
    Require(erodeBright->Process(whiteObj, erodeBrightOut, errMsg), "Bright Erode failed: " + errMsg);
    Require(cv::countNonZero(erodeBrightOut) < whitePixelsBase, "Bright Erode should shrink white object");

    // 暗前景目标 (白色背景 255，黑色目标 0)
    cv::Mat darkObj(60, 60, CV_8UC1, cv::Scalar(255));
    cv::rectangle(darkObj, cv::Rect(25, 25, 10, 10), cv::Scalar(0), -1);
    const int darkPixelsBase = 60 * 60 - cv::countNonZero(darkObj);

    auto dilateDark = registry.Create("Dilate");
    dilateDark->SetParameter("ksize", 5);
    dilateDark->SetParameter("polarity", 1);
    cv::Mat dilDarkOut;
    Require(dilateDark->Process(darkObj, dilDarkOut, errMsg), "Dark Dilate failed: " + errMsg);
    const int darkPixelsAfterDilate = 60 * 60 - cv::countNonZero(dilDarkOut);
    Require(darkPixelsAfterDilate > darkPixelsBase, "Dark-polarity Dilate should expand dark object");
    Require(dilateDark->GenerateCppCode("src", "dst").find("cv::erode") != std::string::npos,
            "Dark-polarity Dilate C++ codegen should emit dual cv::erode");
    Require(dilateDark->GeneratePythonCode("src", "dst").find("cv2.erode") != std::string::npos,
            "Dark-polarity Dilate Python codegen should emit dual cv2.erode");

    auto erodeDark = registry.Create("Erode");
    erodeDark->SetParameter("ksize", 5);
    erodeDark->SetParameter("polarity", 1);
    cv::Mat erodeDarkOut;
    Require(erodeDark->Process(darkObj, erodeDarkOut, errMsg), "Dark Erode failed: " + errMsg);
    const int darkPixelsAfterErode = 60 * 60 - cv::countNonZero(erodeDarkOut);
    Require(darkPixelsAfterErode < darkPixelsBase, "Dark-polarity Erode should shrink dark object");

    // 暗前景开运算去除孤立黑噪点
    cv::Mat darkObjWithNoise = darkObj.clone();
    darkObjWithNoise.at<uchar>(5, 5) = 0;
    auto morphDarkOpen = registry.Create("MorphologyEx");
    Require(morphDarkOpen != nullptr, "MorphologyEx should be registered");
    morphDarkOpen->SetParameter("op", 0); // Open
    morphDarkOpen->SetParameter("ksize", 3);
    morphDarkOpen->SetParameter("polarity", 1);
    cv::Mat morphDarkOpenOut;
    Require(morphDarkOpen->Process(darkObjWithNoise, morphDarkOpenOut, errMsg),
            "Dark MorphologyEx Open failed: " + errMsg);
    Require(morphDarkOpenOut.at<uchar>(5, 5) == 255, "Dark-polarity Open should remove isolated dark noise pixel");

    // HITMISS 对 3 通道图像不应抛出 CV_8UC1 异常
    cv::Mat bgrBinary(40, 40, CV_8UC3, cv::Scalar(0, 0, 0));
    cv::rectangle(bgrBinary, cv::Rect(12, 12, 16, 16), cv::Scalar(255, 255, 255), -1);
    auto morphHitMiss = registry.Create("MorphologyEx");
    morphHitMiss->SetParameter("op", 5); // HITMISS
    morphHitMiss->SetParameter("ksize", 3);
    morphHitMiss->SetParameter("polarity", 1);
    cv::Mat hitMissOut;
    Require(morphHitMiss->Process(bgrBinary, hitMissOut, errMsg),
            "MorphologyEx HITMISS on 3-channel input should succeed: " + errMsg);
    Require(hitMissOut.channels() == 1, "MorphologyEx HITMISS output should be single-channel");

    // 2. AdaptiveThreshold invert 参数与灰度前置代码生成
    // 目标线宽 8px 小于局部邻域 blockSize=17，确保中心暗目标相对邻域均值更暗
    cv::Mat lightBgDarkText(80, 80, CV_8UC3, cv::Scalar(225, 225, 225));
    cv::rectangle(lightBgDarkText, cv::Rect(36, 36, 8, 8), cv::Scalar(35, 35, 35), -1);
    auto adaptiveOp = registry.Create("AdaptiveThreshold");
    Require(adaptiveOp != nullptr, "AdaptiveThreshold should be registered");
    adaptiveOp->SetParameter("blockSize", 16); // 偶数也应自动转为 17
    adaptiveOp->SetParameter("C", 10.0);
    adaptiveOp->SetParameter("invert", true);
    cv::Mat adaptiveOut;
    Require(adaptiveOp->Process(lightBgDarkText, adaptiveOut, errMsg),
            "AdaptiveThreshold failed: " + errMsg);
    Require(adaptiveOut.at<uchar>(40, 40) == 255 && adaptiveOut.at<uchar>(5, 5) == 0,
            "AdaptiveThreshold invert=true should turn dark target white and bright bg black");
    Require(adaptiveOp->GenerateCppCode("src", "dst").find("THRESH_BINARY_INV") != std::string::npos,
            "AdaptiveThreshold C++ codegen should emit THRESH_BINARY_INV when invert=true");

    // 3. LUT index 17 应映射为 OpenCV COLORMAP_TURBO (value=20)
    cv::Mat ramp(1, 256, CV_8UC1);
    for (int c = 0; c < 256; ++c)
    {
        ramp.at<uchar>(0, c) = static_cast<uchar>(c);
    }
    auto lutOp = registry.Create("LUT");
    Require(lutOp != nullptr, "LUT should be registered");
    lutOp->SetParameter("colormap", 17);
    cv::Mat lutOut;
    Require(lutOp->Process(ramp, lutOut, errMsg), "LUT COLORMAP_TURBO failed: " + errMsg);
    cv::Mat expectedTurbo;
    cv::applyColorMap(ramp, expectedTurbo, cv::COLORMAP_TURBO);
    Require(cv::norm(lutOut, expectedTurbo, cv::NORM_INF) == 0.0,
            "LUT index 17 must match cv::COLORMAP_TURBO");
    Require(lutOp->GenerateCppCode("src", "dst").find("COLORMAP_TURBO") != std::string::npos,
            "LUT C++ codegen should reference COLORMAP_TURBO");

    // 4. FitLine 垂直直线防除零溢出与空图检查
    cv::Mat verticalLineImg = cv::Mat::zeros(100, 100, CV_8UC1);
    for (int y = 10; y < 90; ++y)
    {
        verticalLineImg.at<uchar>(y, 50) = 255;
    }
    auto fitLineOp = registry.Create("FitLine");
    Require(fitLineOp != nullptr, "FitLine should be registered");
    cv::Mat fitLineOut;
    Require(fitLineOp->Process(verticalLineImg, fitLineOut, errMsg),
            "FitLine vertical line failed: " + errMsg);
    Require(!fitLineOp->GetResults().empty(), "FitLine should record structured line results");
    Require(fitLineOp->GenerateCppCode("src", "dst").find("clipLine") != std::string::npos,
            "FitLine C++ codegen should use clipLine instead of dividing by vx");

    cv::Mat blankImg = cv::Mat::zeros(50, 50, CV_8UC1);
    Require(!fitLineOp->Process(blankImg, fitLineOut, errMsg),
            "FitLine should return false on blank image");

    // 5. Inpaint 调用 cv::inpaint (TELEA 与 NS)
    cv::Mat bgraScratch(64, 64, CV_8UC4, cv::Scalar(40, 80, 120, 255));
    cv::line(bgraScratch, cv::Point(10, 32), cv::Point(54, 32), cv::Scalar(255, 255, 255, 255), 2);
    auto inpaintOp = registry.Create("Inpaint");
    Require(inpaintOp != nullptr, "Inpaint should be registered");
    inpaintOp->SetParameter("inpaintRadius", 4);
    inpaintOp->SetParameter("method", 1); // INPAINT_NS
    cv::Mat inpaintOut;
    Require(inpaintOp->Process(bgraScratch, inpaintOut, errMsg),
            "Inpaint NS on BGRA image failed: " + errMsg);
    Require(inpaintOut.channels() == 3 && inpaintOut.at<cv::Vec3b>(32, 32)[2] < 200,
            "Inpaint should fill bright scratch pixels using cv::inpaint");

    // 6. SkeletonThinning 4通道 BGRA + invert + 非占位代码生成
    cv::Mat bgraBar(60, 60, CV_8UC4, cv::Scalar(255, 255, 255, 255));
    cv::rectangle(bgraBar, cv::Rect(10, 22, 40, 16), cv::Scalar(0, 0, 0, 255), -1);
    auto skelOp = registry.Create("SkeletonThinning");
    Require(skelOp != nullptr, "SkeletonThinning should be registered");
    skelOp->SetParameter("method", 0);
    skelOp->SetParameter("maxIters", 40);
    skelOp->SetParameter("thresholdVal", 128);
    skelOp->SetParameter("invert", true);
    cv::Mat skelOut;
    Require(skelOp->Process(bgraBar, skelOut, errMsg),
            "SkeletonThinning on 4-channel dark object failed: " + errMsg);
    const int skelPixels = cv::countNonZero(skelOut);
    Require(skelPixels > 10 && skelPixels < 40 * 16,
            "SkeletonThinning with invert=true should produce thin skeleton of dark bar");
    Require(skelOp->GenerateCppCode("src", "dst").find("cv::erode") != std::string::npos,
            "SkeletonThinning C++ codegen should emit real thinning loop");

    // 7. FindContours 结构化结果与 Python codegen (避免 np.int0)
    auto contoursOp = registry.Create("FindContours");
    Require(contoursOp != nullptr, "FindContours should be registered");
    contoursOp->SetParameter("drawType", 2);
    cv::Mat contoursOut;
    Require(contoursOp->Process(whiteObj, contoursOut, errMsg), "FindContours failed: " + errMsg);
    Require(!contoursOp->GetResults().empty(), "FindContours should populate measurement results");
    Require(contoursOp->GeneratePythonCode("src", "dst").find("np.int0") == std::string::npos,
            "FindContours Python codegen must not use removed np.int0");

    // 8. ChannelSplit 1-ch normalize + 4-ch BGRA, CLAHE/EqualizeHist/Invert 4-ch, CropROI 越界裁剪, AI 关键词映射
    cv::Mat lowContrastGray(32, 32, CV_8UC1, cv::Scalar(50));
    lowContrastGray.at<uchar>(10, 10) = 60;
    auto splitOp = registry.Create("ChannelSplit");
    Require(splitOp != nullptr, "ChannelSplit should be registered");
    splitOp->SetParameter("channel", 3); // HSV H
    splitOp->SetParameter("normalize", true);
    cv::Mat splitOut;
    Require(splitOp->Process(lowContrastGray, splitOut, errMsg), "ChannelSplit 1-ch failed");
    double minVal = 0.0, maxVal = 0.0;
    cv::minMaxLoc(splitOut, &minVal, &maxVal);
    Require(std::abs(maxVal - 255.0) < 1e-3, "ChannelSplit 1-ch with normalize=true should stretch to 255");
    Require(splitOp->Process(bgraScratch, splitOut, errMsg), "ChannelSplit 4-ch HSV failed: " + errMsg);

    auto invertOp = registry.Create("Invert");
    Require(invertOp != nullptr, "Invert should be registered");
    invertOp->SetParameter("mode", 1); // B channel only
    invertOp->SetParameter("blend", 100);
    cv::Mat inv4Out;
    Require(invertOp->Process(bgraScratch, inv4Out, errMsg), "Invert 4-ch failed");
    Require(inv4Out.at<cv::Vec4b>(0, 0)[0] == 215 && inv4Out.at<cv::Vec4b>(0, 0)[1] == 80,
            "Invert mode=1 on BGRA should invert B channel while preserving G channel");

    auto claheOp = registry.Create("CLAHE");
    Require(claheOp != nullptr, "CLAHE should be registered");
    cv::Mat claheOut;
    Require(claheOp->Process(bgraScratch, claheOut, errMsg), "CLAHE 4-ch failed: " + errMsg);
    Require(claheOp->GenerateCppCode("src", "dst").find("COLOR_BGRA2GRAY") != std::string::npos,
            "CLAHE C++ codegen should handle 4-channel input");

    auto eqOp = registry.Create("EqualizeHist");
    Require(eqOp != nullptr, "EqualizeHist should be registered");
    eqOp->SetParameter("mode", 0);
    eqOp->SetParameter("blend", 50);
    cv::Mat eqOut;
    Require(eqOp->Process(bgraScratch, eqOut, errMsg), "EqualizeHist 4-ch failed: " + errMsg);
    Require(eqOp->GenerateCppCode("src", "dst").find("gray_dst") != std::string::npos,
            "EqualizeHist mode=0 blend<100 C++ codegen should blend against gray image");

    auto cropOp = registry.Create("CropROI");
    Require(cropOp != nullptr, "CropROI should be registered");
    cropOp->SetParameter("xRatio", 80);
    cropOp->SetParameter("yRatio", 80);
    cropOp->SetParameter("wRatio", 50);
    cropOp->SetParameter("hRatio", 50);
    cv::Mat cropOut;
    Require(cropOp->Process(bgraScratch, cropOut, errMsg), "CropROI clamped region should succeed: " + errMsg);
    Require(cropOp->GenerateCppCode("src", "dst").find("& cv::Rect(0, 0") != std::string::npos,
            "CropROI C++ codegen should clamp ROI to image bounds");

    const ValidatedAiPlan aiMorph = AiResponseValidator::ValidateAndParse(
        QString::fromUtf8("建议先高斯滤波再执行形态学开运算。"));
    bool hasMorphologyEx = false;
    for (const QJsonValue& val : aiMorph.PipelineSteps)
    {
        if (val.toObject().value("name").toString() == "MorphologyEx")
        {
            hasMorphologyEx = true;
            break;
        }
    }
    Require(hasMorphologyEx, "AiResponseValidator should map '形态学' to MorphologyEx");
}

void TestFindLineCaliperTool()
{
    FlowNodeRegistry::Instance().RegisterAllBuiltinNodes();
    auto& flowReg = FlowNodeRegistry::Instance();
    Require(flowReg.Has("FindLineCaliper"), "FindLineCaliper should be registered in FlowNodeRegistry");

    // 1. 垂直暗->亮边缘找线与离群点剔除开关对比
    cv::Mat vertImg(240, 240, CV_8UC1, cv::Scalar(20));
    cv::rectangle(vertImg, cv::Rect(120, 0, 120, 240), cv::Scalar(230), -1);

    // 在上下两个位置制造偏离 20px 的干扰缺陷块（离群跃迁点）
    cv::Mat glitchImg = vertImg.clone();
    cv::rectangle(glitchImg, cv::Rect(100, 42, 20, 14), cv::Scalar(230), -1);
    cv::rectangle(glitchImg, cv::Rect(100, 184, 20, 14), cv::Scalar(230), -1);

    auto caliperNode = flowReg.Create("FindLineCaliper");
    Require(caliperNode != nullptr, "Failed to create FindLineCaliper node");
    caliperNode->SetParameter("numCalipers", 15);
    caliperNode->SetParameter("searchAngleDeg", 0.0); // 从左向右扫垂直边界
    caliperNode->SetParameter("polarity", 0);         // 暗 -> 亮
    caliperNode->SetParameter("edgeSelectMode", 1);   // First Edge 使左凸起产生明显离群跃迁点
    caliperNode->SetParameter("contrastThreshold", 15.0);
    caliperNode->SetParameter("outlierIgnoreCount", 3);
    caliperNode->SetParameter("outlierDistancePx", 3.0);

    FlowNodeInput inputPkt;
    inputPkt.Ports["in"] = FlowPortPacket::FromImage(glitchImg);
    FlowNodeOutput outRobust;
    std::string errMsg;
    Require(caliperNode->Execute(inputPkt, outRobust, errMsg), "FindLineCaliper robust run failed: " + errMsg);

    const QJsonObject& measRobust = outRobust.InspectionPayload.Measurements;
    Require(measRobust.value("findline.found").toBool(), "FindLineCaliper should detect vertical line");
    Require(measRobust.value("findline.outlierCount").toDouble() >= 1.5,
            "FindLineCaliper should reject at least 2 injected outliers");
    Require(std::abs(measRobust.value("findline.centerX").toDouble() - 120.0) < 1.5,
            "Robust FindLineCaliper X should resist outliers near 120px");
    Require(std::abs(std::abs(measRobust.value("findline.angle").toDouble()) - 90.0) < 1.0,
            "Vertical FindLineCaliper angle should be close to 90 deg");

    // 将忽略离群点数设为 0，退化为保留全部点最小二乘，中心 X 应被向左拉偏且 RMS 变大
    caliperNode->SetParameter("outlierIgnoreCount", 0);
    FlowNodeOutput outNoTrim;
    Require(caliperNode->Execute(inputPkt, outNoTrim, errMsg), "FindLineCaliper untrimmed run failed: " + errMsg);
    const QJsonObject& measNoTrim = outNoTrim.InspectionPayload.Measurements;
    Require(measNoTrim.value("findline.outlierCount").toDouble() == 0.0,
            "outlierIgnoreCount=0 must keep all transition points");
    Require(measNoTrim.value("findline.centerX").toDouble() < 118.8 &&
            measNoTrim.value("findline.rmsError").toDouble() > 2.5,
            "Without outlier rejection, least squares fit should reflect outlier pull");

    // 2. 倾斜边缘角度适配与角度 NG 公差判定
    cv::Mat angledImg(260, 260, CV_8UC3, cv::Scalar(25, 25, 25));
    const double slope = std::tan(20.0 * 3.14159265358979323846 / 180.0);
    for (int y = 0; y < angledImg.rows; ++y)
    {
        for (int x = 0; x < angledImg.cols; ++x)
        {
            double edgeY = 130.0 + slope * (x - 130.0);
            if (y >= edgeY)
            {
                angledImg.at<cv::Vec3b>(y, x) = cv::Vec3b(220, 220, 220);
            }
        }
    }

    auto angledNode = flowReg.Create("FindLineCaliper");
    angledNode->SetParameter("numCalipers", 15);
    angledNode->SetParameter("searchAngleDeg", 110.0); // 沿 +20° 斜线法线方向 (90+20) 从暗向亮扫
    angledNode->SetParameter("polarity", 0);
    angledNode->SetParameter("outlierIgnoreCount", 2);
    angledNode->SetParameter("outlierDistancePx", 2.5);
    angledNode->SetParameter("minLineAngleDeg", 15.0);
    angledNode->SetParameter("maxLineAngleDeg", 25.0);
    angledNode->SetParameter("enableVerdict", true);

    FlowNodeInput angledIn;
    angledIn.Ports["in"] = FlowPortPacket::FromImage(angledImg);
    FlowNodeOutput angledOut;
    Require(angledNode->Execute(angledIn, angledOut, errMsg), "FindLineCaliper angled run failed: " + errMsg);
    const double detectedAng = angledOut.InspectionPayload.Measurements.value("findline.angle").toDouble();
    Require(std::abs(detectedAng - 20.0) < 1.5,
            "Angled FindLineCaliper should recover ~20 deg slope, got " + std::to_string(detectedAng));
    Require(angledOut.Verdict == NodeVerdictStatus::Pass, "Angled line within tolerance should pass");

    // 收窄角度公差验证 NG 判定
    angledNode->SetParameter("minLineAngleDeg", -5.0);
    angledNode->SetParameter("maxLineAngleDeg", 5.0);
    FlowNodeOutput angledNgOut;
    Require(angledNode->Execute(angledIn, angledNgOut, errMsg), "FindLineCaliper NG check failed: " + errMsg);
    Require(angledNgOut.Verdict == NodeVerdictStatus::Fail, "Out-of-tolerance angle should fail verdict");

    Require(angledNode->GenerateCppCode({{"in", "src"}}, {{"out", "dst"}}).find("cv::fitLine") != std::string::npos,
            "FindLineCaliper C++ codegen should emit cv::fitLine");
    Require(angledNode->GeneratePythonCode({{"in", "src"}}, {{"out", "dst"}}).find("cv2.fitLine") != std::string::npos,
            "FindLineCaliper Python codegen should emit cv2.fitLine");

    // 3. 默认参数（任意极性）在橙色亮矩形右边界(亮->暗)上的即时检出测试
    cv::Mat orangeEdgeImg(260, 320, CV_8UC3, cv::Scalar(40, 40, 40));
    cv::rectangle(orangeEdgeImg, cv::Rect(50, 40, 150, 160), cv::Scalar(0, 165, 255), -1); // 亮橙色区域右边界 x=200

    auto defaultNode = flowReg.Create("FindLineCaliper");
    Require(defaultNode != nullptr, "Failed to create default FindLineCaliper");
    RoiRegion measRoi;
    measRoi.Id = "roi_orange_edge";
    measRoi.Role = RoiRole::Measurement;
    measRoi.Shape = RoiShapeType::RotatedRect;
    measRoi.Center = cv::Point2d(200.0, 120.0);
    measRoi.Width = 76.0;
    measRoi.Height = 180.0;
    measRoi.AngleDeg = 0.0;
    defaultNode->SetRois({ measRoi });

    FlowNodeInput defaultIn;
    defaultIn.Ports["in"] = FlowPortPacket::FromImage(orangeEdgeImg);
    FlowNodeOutput defaultOut;
    Require(defaultNode->Execute(defaultIn, defaultOut, errMsg), "Default FindLineCaliper failed: " + errMsg);
    Require(defaultOut.InspectionPayload.Measurements.value("findline.found").toBool(),
            "Default polarity (Any Polarity) should detect bright-to-dark edge in ROI");
    Require(std::abs(defaultOut.InspectionPayload.Measurements.value("findline.centerX").toDouble() - 200.0) < 1.5,
            "Default FindLineCaliper should locate right edge near x=200");
}

void TestFlowGraphOrientationAndVerticalLayout()
{
    auto& flowReg = FlowNodeRegistry::Instance();
    FlowGraph graph;
    Require(graph.GetOrientation() == FlowOrientation::Horizontal,
            "Default FlowGraph orientation should be Horizontal");

    std::string idSrc = graph.AddNode(flowReg.Create("ImageSource"), QPointF(0, 0));
    std::string idLoc = graph.AddNode(flowReg.Create("TemplateLocate"), QPointF(0, 0));
    std::string idBlob = graph.AddNode(flowReg.Create("BlobInspection"), QPointF(0, 0));
    std::string err;
    Require(!graph.AddEdge(idSrc, "out", idLoc, "in", err).empty(), "Connect src -> loc failed: " + err);
    Require(!graph.AddEdge(idSrc, "out", idBlob, "in", err).empty(), "Connect src -> blob failed: " + err);

    // 1. 水平排版：下游节点在右侧，同层并行分支纵向排列
    graph.AutoLayout();
    const FlowGraphNode* nSrc = graph.FindNode(idSrc);
    const FlowGraphNode* nLoc = graph.FindNode(idLoc);
    const FlowGraphNode* nBlob = graph.FindNode(idBlob);
    Require(nSrc && nLoc && nBlob, "FlowGraph nodes missing");
    Require(nLoc->Position.x() > nSrc->Position.x(), "Horizontal layout should place downstream nodes to the right");
    Require(nBlob->Position.y() > nLoc->Position.y(), "Horizontal layout should stack parallel branches vertically");

    // 2. 切换至纵向流程并自动重排：下游节点在下方，同层并行分支横向并列
    graph.SetOrientation(FlowOrientation::Vertical, true);
    Require(graph.GetOrientation() == FlowOrientation::Vertical, "FlowGraph orientation should switch to Vertical");
    Require(nLoc->Position.y() > nSrc->Position.y(), "Vertical layout should place downstream nodes below upstream");
    Require(nBlob->Position.x() > nLoc->Position.x(), "Vertical layout should arrange parallel branches horizontally");
    Require(std::abs(nBlob->Position.y() - nLoc->Position.y()) < 1e-6, "Same depth nodes in Vertical mode should share Y");

    // 3. JSON 序列化往返保持方向设置，且缺失字段的旧工程默认回退为水平方向
    QJsonObject verticalJson = graph.ToJson();
    Require(verticalJson["orientation"].toString() == "vertical", "FlowGraph JSON should persist vertical orientation");
    FlowGraph restored;
    Require(restored.FromJson(verticalJson, err), "FlowGraph FromJson vertical failed: " + err);
    Require(restored.GetOrientation() == FlowOrientation::Vertical, "Restored graph should preserve Vertical orientation");

    QJsonObject legacyJson = verticalJson;
    legacyJson.remove("orientation");
    FlowGraph restoredLegacy;
    Require(restoredLegacy.FromJson(legacyJson, err), "FlowGraph FromJson legacy failed: " + err);
    Require(restoredLegacy.GetOrientation() == FlowOrientation::Horizontal, "Legacy graph JSON should default to Horizontal");
}
}

int main(int argc, char* argv[])
{
    QCoreApplication application(argc, argv);
    try
    {
        TestRegistryAndParameterValidation();
        TestGeneralOperators();
        TestTemplateMatching();
        TestRansacCircle();
        TestUtf8ImageIo();
        TestProjectRoundTripAndTransactionalLoad();
        TestPipelineExceptionBoundary();
        TestMatUtilsColorIntegrity();
        TestPixelProbeFormatting();
        TestContourVisibilityAndCanvasMode();
        TestAppSettingsPathPersistence();
        TestPipelineBulkEnableDisable();
        TestInteractiveMaskMultipleShapes();
        TestBranchPipelineAndDualImageArithmetic();
        TestOperatorMetadataAndValidation();
        TestObjectCounter();
        TestDefectDetector();
        TestGeometryMeasurement();
        TestProjectManagerV2WithTasks();
        TestAiResponseValidator();
        TestLiveAiProviderAndModelsFetch();
        TestAiProviderProfilesManager();
        TestAiThinkingProcessExtraction();
        TestLiveAiConnectivityAndLatency();
        TestFlowGraphDagAndConditionalBranch();
        TestFixtureRoiFollowAndFlowDrivenInspection();
        TestImageSourceExternalFileOverride();
        TestRoiInverseTransformAndOverlay();
        TestMorphologyPolarityAndOperatorFixes();
        TestFindLineCaliperTool();
        TestFlowGraphOrientationAndVerticalLayout();
        std::cout << "All VisionStudio core tests passed." << std::endl;
        return 0;
    }
    catch (const std::exception& ex)
    {
        std::cerr << "Test failure: " << ex.what() << std::endl;
        return 1;
    }
}
