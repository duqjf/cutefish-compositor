// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CUTEFISH_CORE_COMPOSITOR_OPTIONS_H_
#define CUTEFISH_CORE_COMPOSITOR_OPTIONS_H_

#include <optional>
#include <string>
#include <vector>

#include "compositor/output_scale.h"

namespace cutefish::core {

struct CompositorOptions {
    // Empty after reporting a validation failure; exits for --help, --version and unknown options.
    static std::optional<CompositorOptions> parse(int argc, char **argv);

    std::string socketName;
    std::string drmDevice;
    bool noDrm = false;
    int headlessOutputs = 1;
    bool wmDemo = false;
    bool wmDemoScript = false;
    std::string shellControlSocket;
    bool login = false;
    // -1 when the session passed none.
    int readyFd = -1;
    std::vector<std::string> clipboardClients;
    std::vector<std::string> captureClients;
    std::vector<std::string> computerControlClients;
    std::vector<std::string> windowPlacementClients;
    // Empty means the saved selection.
    std::string inputMethodId;
    compositor::OutputScale scale;
    double animationDurationScale = 1;
    std::string displayConfigService;
    bool xwayland = true;
    bool xwaylandSoftware = false;
    std::string xwaylandReadyFile;
    // base::logging rules, e.g. "cutefish.compositor.debug=true".
    std::string logRules;

    bool demoEnabled() const { return wmDemo || wmDemoScript; }
};

// The screenshot tool and the recorder are not among them: anyone could run them.
std::vector<std::string> captureExecutables(const CompositorOptions &options);

// Where the administrator lists more trusted clients than the session passes.
inline constexpr char kTrustedClientsFile[] = "/etc/cutefish/trusted-clients.conf";

// Adds the executables listed in `path`, an INI file with the groups
// [Clipboard], [Capture], [ComputerControl] and [WindowPlacement], each key
// naming one executable by its absolute path. A trusted client can read the
// clipboard or the screen, so the file only counts when root owns it and no
// one else may write it; `requireRootOwner` is false only in tests. Returns
// whether the file was read.
bool addTrustedClients(CompositorOptions &options, const std::string &path = kTrustedClientsFile,
                       bool requireRootOwner = true);

} // namespace cutefish::core

#endif // CUTEFISH_CORE_COMPOSITOR_OPTIONS_H_
