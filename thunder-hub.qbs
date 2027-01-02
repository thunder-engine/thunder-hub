import qbs
import qbs.Process
import qbs.TextFile

Project {
    id: thunder

    property string COMPANY_NAME: "ThunderEngine"
    property string PRODUCT_NAME: "ThunderHub"
    property string EDITOR_NAME: "WorldEditor"

    // The product version. If the current commit is tagged (a release build),
    // the tag is the single source of truth; otherwise the fallback value below is used.
    Probe {
        id: versionProbe
        property string tag
        configure: {
            var proc = new Process();
            try {
                proc.setWorkingDirectory(thunder.sourceDirectory);
                if (proc.exec("git", ["describe", "--tags", "--exact-match"], true) === 0) {
                    var out = proc.readStdOut().trim();
                    if (/^\d+(\.\d+)*$/.test(out)) {
                        found = true;
                        tag = out;
                    }
                }
            } catch (e) {
                // git is not available or this is not a repository; use the fallback version
            } finally {
                proc.close();
            }
        }
    }

    property string PRODUCT_VERSION: versionProbe.found ? versionProbe.tag : "2027.2"

    // Short git hash of the current commit, used to identify the build in the window title.
    Probe {
        id: hashProbe
        property string hash
        configure: {
            var proc = new Process();
            try {
                proc.setWorkingDirectory(thunder.sourceDirectory);
                if (proc.exec("git", ["rev-parse", "--short", "HEAD"], true) === 0) {
                    var out = proc.readStdOut().trim();
                    if (out) {
                        found = true;
                        hash = out;
                    }
                }
            } catch (e) {
                // git is not available or this is not a repository; no hash is shown
            } finally {
                proc.close();
            }
        }
    }

    property string GIT_HASH: hashProbe.found ? hashProbe.hash : ""

    property string bundle: {
        if(qbs.targetOS.contains("darwin")) {
            return  "/" + PRODUCT_NAME + ".app/Contents"
        }
        return "";
    }

    Probe {
        id: probe
        property string YEAR
        configure: {
            YEAR = new Date().getFullYear().toString()
        }
    }

    property string COPYRIGHT_YEAR: probe.YEAR

    property string RESOURCE_ROOT: "res"

    property string PREFIX: ""
    property string PLATFORM_PATH: "hub"
    property string BIN_PATH: PLATFORM_PATH + bundle
    property string QTPLUGINS_PATH: BIN_PATH + "/plugins"
    property string QML_PATH: BIN_PATH + "/qml"

    property stringList defines: {
        var result  = [
            "COMPANY_NAME=\"" + COMPANY_NAME + "\"",
            "PRODUCT_NAME=\"" + PRODUCT_NAME + "\"",
            "PRODUCT_VERSION=\"" + PRODUCT_VERSION + "\"",
            "GIT_HASH=\"" + GIT_HASH + "\"",
            "EDITOR_NAME=\"" + EDITOR_NAME + "\"",
            "COPYRIGHT_YEAR=" + COPYRIGHT_YEAR
        ];
        return result;
    }

    references: [
        "hub/ThunderHub.qbs",
        "build/install.qbs",
        "thirdparty/thirdparty.qbs"
    ]
}

