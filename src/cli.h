#pragma once

#include <QStringList>
#include <QTextStream>

// `omadiff check`: compares two files with no window, for scripts, tests and
// agents. Takes what follows "check" on the command line. Returns 0 when the
// files match, 1 when they differ, and 2 when they could not be compared,
// like diff does.
int runCheck(const QStringList &arguments, QTextStream &out, QTextStream &err);
