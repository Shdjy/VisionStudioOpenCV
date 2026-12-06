#include "NodePropertyDialog.h"
#include <algorithm>
#include <QHBoxLayout>
#include <QPushButton>
#include <QVBoxLayout>

NodePropertyDialog::NodePropertyDialog(QWidget* parent)
    : QDialog(parent, Qt::Window | Qt::WindowCloseButtonHint | Qt::WindowTitleHint)
{
    setWindowTitle("节点参数与 ROI 编辑");
    resize(450, 720);
    setMinimumWidth(380);
    setMinimumHeight(500);

    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(6, 6, 6, 6);
    mainLayout->setSpacing(6);

    _propertyPanel = new PropertyPanel(this);
    mainLayout->addWidget(_propertyPanel, 1);

    auto* btnLayout = new QHBoxLayout();
    auto* btnRun = new QPushButton("▶ 执行流程图", this);
    btnRun->setStyleSheet("background-color: #2e7d32; color: white; font-weight: bold; padding: 5px 12px;");
    connect(btnRun, &QPushButton::clicked, this, &NodePropertyDialog::RunFlowRequested);

    auto* btnClose = new QPushButton("关闭", this);
    connect(btnClose, &QPushButton::clicked, this, &QDialog::hide);

    btnLayout->addWidget(btnRun);
    btnLayout->addStretch(1);
    btnLayout->addWidget(btnClose);
    mainLayout->addLayout(btnLayout);
}

void NodePropertyDialog::OpenForNode(const QString& nodeId, const QString& nodeDisplayTitle)
{
    if (!_propertyPanel)
    {
        return;
    }

    if (!isVisible())
    {
        _propertyPanel->SetPrincipleDocVisible(false);
    }

    _propertyPanel->SetCurrentNode(nodeId);
    if (!nodeDisplayTitle.isEmpty())
    {
        setWindowTitle("⚙️ 参数与 ROI 编辑 - " + nodeDisplayTitle);
    }
    else
    {
        setWindowTitle("⚙️ 节点参数与 ROI 编辑");
    }

    if (!_hasPositioned && parentWidget())
    {
        const int targetHeight = std::min(720, std::max(540, parentWidget()->height() - 100));
        resize(width(), targetHeight);
        QPoint parentTopRight = parentWidget()->mapToGlobal(QPoint(parentWidget()->width(), 0));
        const int posX = std::max(40, parentTopRight.x() - width() - 30);
        const int posY = std::max(40, parentTopRight.y() + 60);
        move(posX, posY);
        _hasPositioned = true;
    }

    show();
    raise();
    activateWindow();
}
