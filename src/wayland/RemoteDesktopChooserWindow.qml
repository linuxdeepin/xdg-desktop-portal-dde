// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
// SPDX-License-Identifier: LGPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import screencast 1.0
import org.deepin.dtk 1.0 as D

D.DialogWindow {
    id: root
    readonly property int dialogWidth: screenSharingEnabled ? 680 : 520
    readonly property int dialogHeight: screenSharingEnabled ? 392 : 300

    width: dialogWidth
    height: dialogHeight
    minimumWidth: dialogWidth
    minimumHeight: dialogHeight
    maximumWidth: dialogWidth
    maximumHeight: dialogHeight
    modality: Qt.WindowModal

    property string clientAppName
    property bool keyboardRequested: false
    property bool pointerRequested: false
    property bool screenSharingEnabled: false
    property alias keyboardEnabled: keyboardCheckBox.checked
    property alias pointerEnabled: pointerCheckBox.checked
    property alias allowRestore: restoreCheckBox.checked
    property alias outputIndex: screensView.currentIndex
    property var outputsModel: screensView.model
    readonly property real itemMargin: 10
    readonly property real scrollBarMargin: 50

    signal accept()
    signal reject()

    ColumnLayout {
        width: parent.width
        spacing: 8

        Label {
            text: qsTr("Application [%1] requests remote desktop access").arg(root.clientAppName)
            font.bold: true
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideMiddle
        }
        Label {
            text: qsTr("Choose what the application may control and share")
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideMiddle
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: root.itemMargin
            Layout.rightMargin: root.itemMargin
            spacing: root.itemMargin * 2

            ColumnLayout {
                visible: root.keyboardRequested || root.pointerRequested
                Layout.preferredWidth: root.screenSharingEnabled ? 220 : implicitWidth
                Layout.fillWidth: !root.screenSharingEnabled
                Layout.alignment: Qt.AlignTop
                spacing: root.itemMargin

                Label {
                    id: inputTitle
                    text: qsTr("Remote input")
                    font.bold: true
                    Layout.fillWidth: true
                    Layout.preferredHeight: root.screenSharingEnabled
                                            ? Math.max(implicitHeight, sharingTitle.implicitHeight)
                                            : implicitHeight
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignTop
                    wrapMode: Text.WordWrap
                }

                Background {
                    radius: screenBackground.radius
                    darkColor: screenBackground.darkColor
                    lightColor: screenBackground.lightColor
                    Layout.fillWidth: true
                    Layout.minimumHeight: root.screenSharingEnabled
                                          ? screenBackground.viewHeight
                                          : inputOptions.implicitHeight + root.itemMargin * 2
                    Layout.preferredHeight: Layout.minimumHeight
                    Layout.maximumHeight: Layout.minimumHeight

                    ColumnLayout {
                        id: inputOptions
                        anchors.top: parent.top
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.margins: root.itemMargin
                        spacing: root.itemMargin
                        CheckBox {
                            id: keyboardCheckBox
                            Layout.fillWidth: true
                            visible: root.keyboardRequested
                            checked: root.keyboardRequested
                            text: qsTr("Keyboard")
                        }
                        CheckBox {
                            id: pointerCheckBox
                            Layout.fillWidth: true
                            visible: root.pointerRequested
                            checked: root.pointerRequested
                            text: qsTr("Mouse and touchpad")
                        }
                    }
                }
            }

            ColumnLayout {
                visible: root.screenSharingEnabled
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.alignment: Qt.AlignTop
                spacing: root.itemMargin

                Label {
                    id: sharingTitle
                    text: qsTr("Select the screen to share")
                    font.bold: true
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.max(implicitHeight, inputTitle.implicitHeight)
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignTop
                    wrapMode: Text.WordWrap
                    Layout.alignment: Qt.AlignTop | Qt.AlignHCenter
                }

                Background {
                    id: screenBackground
                    readonly property real viewHeight: delegateHeight * 5
                    radius: 6
                    readonly property real delegateHeight: 36
                    darkColor: "black"
                    lightColor: "white"

                    Layout.fillWidth: true
                    Layout.minimumHeight: viewHeight
                    Layout.preferredHeight: viewHeight
                    Layout.maximumHeight: viewHeight

                    OutputListView {
                        id: screensView
                        anchors.fill: parent
                        rightMargin: root.scrollBarMargin
                        model: ScreenListModel {}
                        itemHeight: screenBackground.delegateHeight
                        currentIndex: -1
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: root.itemMargin
            CheckBox {
                id: restoreCheckBox
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                checked: true
                text: qsTr("Allow restoring on future sessions")
            }

            Row {
                spacing: root.itemMargin

                Button {
                    text: qsTr("Allow")
                    enabled: root.screenSharingEnabled
                             ? root.outputIndex >= 0
                             : (root.keyboardEnabled || root.pointerEnabled)
                    onClicked: root.accept()
                }
                D.RecommandButton {
                    text: qsTr("Reject")
                    onClicked: root.reject()
                }
            }
        }
    }
}
