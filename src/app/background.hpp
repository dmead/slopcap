// Work done on a thread of its own, and something done with its result back on the GUI thread once it is over: making
// the plate solver's index, reading the star catalogues, a solve.
//
// On a thread Qt starts (QThread::create), not a std::thread. A std::thread that makes a QObject (a QFile, say) gets
// Qt's per-thread data, and Qt frees that in a thread_local's destructor as the thread ends. With MinGW's static build
// std::thread is a winpthreads thread, and winpthreads, when the thread's function returns, first frees GCC's emulated
// thread-locals (its key destructors), and only then do the thread_local destructors run: Qt's then reads its
// thread's data as null and faults (an access violation in qthread_win.cpp's set_thread_data clean-up; Windows logs
// it as a crash of slopcap.exe and keeps a suspended copy for its report, seen on the NUC on 2026-12-09 each time the
// Tycho-2 index was made). A QThread is started with _beginthreadex, where the destructors run first.
#pragma once

#include <QObject>
#include <QThread>

#include <utility>

namespace slopcap::app {

/// Runs `work` on a new thread, then `done` on `context`'s thread (unless `context` is gone by then). Hand results
/// from one to the other through something both hold (a std::shared_ptr).
template <class Work, class Done>
void inBackground(QObject* context, Work work, Done done) {
    QThread* t = QThread::create(std::move(work));
    QObject::connect(t, &QThread::finished, context, std::move(done));
    QObject::connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start();
}

}  // namespace slopcap::app
