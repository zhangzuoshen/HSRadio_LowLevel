QT += core qml quick
QT -= gui

TEMPLATE = app
TARGET = hsradio_coreui_test

CONFIG += console c++11
CONFIG -= app_bundle

# HSRadioCore UI 调试程序：QML 经 contextProperty "radio" 访问 RadioProxy。
# 纯客户端，通过 HSMConnecter::regist 接入平台 DBus；不编任何服务端实现。
# QML 用 qrc 嵌入，部署只需一个二进制。

INCLUDEPATH += $$PWD/include \
               $$PWD/../platform/HSMessageFramework/include \
               $$PWD/../platform/HSCommon/include \
               $$PWD/../platform/HSTL/include \
               $$PWD/../thirdparty

HEADERS += \
    $$PWD/hsradio_coreui_test/RadioProxy.h \
    $$PWD/include/hsradio/core/HSRadioMsgDefs.h

SOURCES += \
    $$PWD/hsradio_coreui_test/main.cpp \
    $$PWD/hsradio_coreui_test/RadioProxy.cpp

RESOURCES += $$PWD/hsradio_coreui_test/main.qrc

if (linux-oe-g++|linux-imx6-g++) {
    message(HS_OS_ARM [$${TARGET}])
    DEFINES += HS_OS_ARM
    linux-oe-g++ {
       DEFINES += HS_OS_IMX8
    } else:linux-imx6-g++ {
       DEFINES += HS_OS_IMX6
    }
} else:win32 {
   message(HS_OS_WIN [$${TARGET}])
   DEFINES += HS_OS_WIN
   msvc:DEFINES += HS_CC_MSVC
} else:unix {
   message(HS_OS_LINUX [$${TARGET}])
   DEFINES += HS_OS_LINUX
} else {
   message(HS_OS_NONE [$${TARGET}])
}

isEmpty(HS_SYSROOT_DIR):HS_SYSROOT_DIR = $$getenv(SDKTARGETSYSROOT)
isEmpty(HS_NATIVE_SYSROOT_DIR):HS_NATIVE_SYSROOT_DIR = /home/zhangzuoshen/workspace/3vx/rootfs_ubuntu

contains(DEFINES, HS_OS_ARM){
    LIBS += -L$${HS_SYSROOT_DIR}/app/usr/lib -lHSLogger -lHSMessageFramework  -lHSDataStorage -lssl -lcrypto
}
contains(DEFINES, HS_OS_LINUX) {
    CONFIG += c++14
    INCLUDEPATH += \
        $${HS_NATIVE_SYSROOT_DIR}/usr/include \
        $${HS_NATIVE_SYSROOT_DIR}/usr/include/x86_64-linux-gnu

    LIBS += -L$${HS_NATIVE_SYSROOT_DIR}/app/usr/lib -lHSLogger -lHSMessageFramework -lHSDataStorage
}

contains(DEFINES, HS_OS_ARM){
    equals(TEMPLATE, lib) {
        TARGETDIR = /app/usr/lib64
    } else:equals(TEMPLATE, app) {
        TARGETDIR = /data/usr/bin
    }
    message("install" $${TARGET}" => "$${TARGETDIR})


    target.path = $${TARGETDIR}
    INSTALLS += target
}