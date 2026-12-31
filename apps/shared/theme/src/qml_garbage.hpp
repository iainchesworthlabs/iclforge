#pragma once

#include <QByteArray>
#include <QtEnvironmentVariables>

namespace iclforge::inline v1::theme {

// Makes Qt collect a QML engine's garbage in one go. Call it before the first
// QML engine is made, which reads the setting once.
//
// By default Qt spreads a collection over many short steps, and those can lose
// what is in use (Qt 6.10.2 and 6.12.0). The functions and values of an object
// declared in QML are kept alive through its parents, but the root of a
// component gets its parent only once the whole component has been made
// (QQmlObjectCreator::createInstance). A step that marks the live objects at
// that moment misses what the component holds so far, and the end of the
// collection frees it: Hearth's window lost parts of up to 85 of its 707
// objects, in about one window of thirty. The next call of such a function is a
// crash with Qt 6.10.2 and a TypeError with 6.12.0. A collection in one go
// starts and ends while the component is still being made, and until then its
// objects are on the engine's stack, which is marked too.
//
// The price is one pause in place of many, of 1 to 11 ms as measured in Hearth's
// window. The variable is Qt's own, and a value that a person has set stays.
inline void collect_qml_garbage_in_one_go() {
    if (qEnvironmentVariableIsEmpty("QV4_GC_TIMELIMIT")) {
        qputenv("QV4_GC_TIMELIMIT", QByteArrayLiteral("0"));
    }
}

}  // namespace iclforge::theme
