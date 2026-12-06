#pragma once

#include <QWidget>
#include <QGraphicsView>
#include <QGraphicsScene>
#include <QGraphicsPixmapItem>
#include <QGraphicsPathItem>
#include <QGraphicsEllipseItem>
#include <QGraphicsTextItem>
#include <opencv2/opencv.hpp>
#include "../utils/MatUtils.h"
#include "../core/RoiModel.h"

namespace Ui {
class ImageViewer;
}

enum class ViewCompareMode
{
    Single = 0,       // 单图模式
    SplitSlider = 1,  // 卷帘滑动对比
    SideBySide = 2,   // 左右并排对比
    TopBottom = 3     // 上下并排对比
};

/**
 * @brief 测线灰度与梯度剖面采样数据
 */
struct LineProfileData
{
    QPointF startPoint;
    QPointF endPoint;
    double lengthPx = 0.0;
    std::vector<float> samplePositions;
    std::vector<float> grayValues;
    std::vector<float> bValues;
    std::vector<float> gValues;
    std::vector<float> rValues;
    std::vector<float> gradientValues;
    int maxGradientIndex = -1;
    QPointF maxGradientPoint;
    float maxGradientValue = 0.0f;
    bool hasRgb = false;
};

class ImageViewer : public QWidget
{
    Q_OBJECT

public:
    explicit ImageViewer(QWidget* parent = nullptr);
    ~ImageViewer() override;

    /**
     * @brief 设置待展示的图像与原图
     */
    void SetImage(const cv::Mat& processedMat, const cv::Mat& originalMat = cv::Mat());

    /**
     * @brief 获取当前展示的核心图像
     */
    const cv::Mat& GetCurrentImage() const { return _currentProcessedMat; }

    /**
     * @brief 设置并叠加显示交互式 ROI 列表（支持位置修正跟随预览与拖拽调整）
     * @param rois 节点配置的 ROI 列表
     * @param fixture 可选位置修正基准指针
     * @param editable 是否允许在主视口拖拽调整已有 ROI
     */
    void SetRoisOverlay(
        const std::vector<RoiRegion>& rois,
        const FixturePose* fixture = nullptr,
        bool editable = true);

    /**
     * @brief 开启主视口交互绘制新 ROI 模式
     * @param role ROI 角色（定位/识别/屏蔽/测量）
     * @param shape ROI 几何形状
     */
    void StartRoiDrawing(RoiRole role, RoiShapeType shape);

    /**
     * @brief 退出 ROI 绘制模式
     */
    void StopRoiDrawing();

public slots:
    void ZoomIn();
    void ZoomOut();
    void ZoomFit();
    void ZoomOriginal();
    void SetLineProfileActive(bool active);

signals:
    void PixelHovered(const PixelProbeInfo& probeInfo);
    void ImageUpdated(const cv::Mat& mat);
    void LineProfileUpdated(const LineProfileData& profileData);
    void LineProfileModeChanged(bool active);
    void RoisUpdated(const std::vector<RoiRegion>& rois);
    void RoiDrawCompleted(const RoiRegion& newRoi);

protected:
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void OnCompareModeChanged(int index);
    void OnSplitSliderChanged(int value);
    void OnSyncViewsToggled(bool checked);

private:
    Ui::ImageViewer* ui;

    // 处理图视口场景 (主视口)
    QGraphicsScene* _scene = nullptr;
    QGraphicsPixmapItem* _pixmapItem = nullptr;
    double _scaleFactor = 1.0;

    // 原图独立视口场景
    QGraphicsScene* _sceneSource = nullptr;
    QGraphicsPixmapItem* _pixmapItemSource = nullptr;
    double _scaleFactorSource = 1.0;

    cv::Mat _currentProcessedMat;
    cv::Mat _currentOriginalMat;

    ViewCompareMode _compareMode = ViewCompareMode::Single;
    int _splitPercent = 50;
    bool _isSyncViews = false;
    QGraphicsView* _lastActiveView = nullptr;
    bool _isSyncing = false; // 防递归死循环

    // 测线剖面交互状态
    bool _isLineProfileMode = false;
    bool _isDrawingLine = false;
    int _dragHandle = 0; // 0: None, 1: Start, 2: End
    QPointF _profileStartPt;
    QPointF _profileEndPt;
    bool _hasValidProfileLine = false;

    // 测线矢量图元
    QGraphicsPathItem* _profileLineItem = nullptr;
    QGraphicsEllipseItem* _startHandleItem = nullptr;
    QGraphicsEllipseItem* _endHandleItem = nullptr;
    QGraphicsTextItem* _profileTextItem = nullptr;

    // 交互式 ROI 叠加与绘制状态
    std::vector<RoiRegion> _roiOverlayList;
    FixturePose _activeFixture;
    bool _hasActiveFixture = false;
    bool _roiEditable = false;
    std::vector<QGraphicsItem*> _roiGraphicsItems;

    enum class RoiDragMode
    {
        None = 0,
        MoveBody = 1,
        ResizeNW = 2,
        ResizeN = 3,
        ResizeNE = 4,
        ResizeE = 5,
        ResizeSE = 6,
        ResizeS = 7,
        ResizeSW = 8,
        ResizeW = 9,
        RotateHandle = 10,
        CircleRadius = 11,
        RingInnerRadius = 12,
        PolygonVertex = 13
    };

    struct RoiHandleInfo
    {
        RoiDragMode Mode = RoiDragMode::None;
        QPointF ScenePos;
        int VertexIndex = -1;
    };

    bool _isRoiDrawMode = false;
    RoiRole _drawRole = RoiRole::Inspection;
    RoiShapeType _drawShape = RoiShapeType::Rectangle;
    bool _isDraggingNewRoi = false;
    QPointF _roiStartPt;
    QPointF _roiCurrentPt;
    std::vector<cv::Point2d> _polygonDraftPts;
    QGraphicsPathItem* _roiDraftItem = nullptr;

    int _roiDragIndex = -1;
    RoiDragMode _roiDragMode = RoiDragMode::None;
    int _roiDragVertexIndex = -1;
    QPointF _roiDragStartPt;
    RoiRegion _roiDragStartDisp;
    RoiShapeType _roiDragOriginalShape = RoiShapeType::Rectangle;

    int _roiHoverIndex = -1;
    RoiDragMode _roiHoverMode = RoiDragMode::None;
    int _roiHoverVertexIndex = -1;

    void ClearRoiGraphicsItems();
    void RenderRoisOverlay();
    void UpdateRoiDraftVisual();
    RoiRegion BuildDrawnRoi() const;
    RoiRegion GetDisplayRoi(int index) const;
    QPainterPath BuildRoiPainterPath(const RoiRegion& dispRoi) const;
    std::vector<RoiHandleInfo> ComputeRoiHandles(const RoiRegion& dispRoi) const;
    bool HitTestRoiInteraction(const QPointF& scenePos, int& outIndex, RoiDragMode& outMode, int& outVertexIdx) const;
    Qt::CursorShape GetCursorForRoiDragMode(const RoiRegion& dispRoi, RoiDragMode mode) const;
    void ApplyRoiDragAtScenePos(const QPointF& scenePos);
    void UpdateRoiHoverState(const QPointF& scenePos);

    void RenderDisplay();
    void UpdateZoomLabel();
    void HandleMouseMove(QGraphicsView* view, const QPointF& scenePos);
    void UpdateProfileLineVisual();
    void CalculateAndEmitLineProfile();

    void ZoomInView(QGraphicsView* view, double& scale);
    void ZoomOutView(QGraphicsView* view, double& scale);
    void ZoomFitView(QGraphicsView* view, QGraphicsPixmapItem* item, double& scale);
    void ZoomOriginalView(QGraphicsView* view, double& scale);
    void SyncViewportState(QGraphicsView* sourceView, QGraphicsView* targetView);
};
