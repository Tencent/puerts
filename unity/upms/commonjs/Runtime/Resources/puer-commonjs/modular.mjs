/*
 * Tencent is pleased to support the open source community by making Puerts available.
 * Copyright (C) 2020 Tencent.  All rights reserved.
 * Puerts is licensed under the BSD 3-Clause License, except for the third-party components listed in the file 'LICENSE' which may be subject to their corresponding license terms. 
 * This file is subject to the terms and conditions defined in file 'LICENSE', which is part of this source code package.
 */

var global = global || globalThis || (function () { return this; }());
    
let moduleCache = Object.create(null);
let tmpModuleStorage = []; // sid to module

function addModule(m) {
    for (var i = 0; i < tmpModuleStorage.length; i++) {
        if (!tmpModuleStorage[i]) {
            tmpModuleStorage[i] = m;
            return i;
        }
    }
    return tmpModuleStorage.push(m) - 1;
}

function getModuleBySID(id) {
    return tmpModuleStorage[id];
}

let buildinModule = Object.create(null);
function executeModule(fullPath, script, debugPath, sid) {
    sid = (typeof sid == 'undefined') ? 0 : sid;
    let fullPathInJs = fullPath.replace(/\\/g, '\\\\');
    let fullDirInJs = (fullPath.indexOf('/') != -1) ? fullPath.substring(0, fullPath.lastIndexOf("/")) : fullPath.substring(0, fullPath.lastIndexOf("\\")).replace(/\\/g, '\\\\');
    let exports = {};
    let module = puer.getModuleBySID(sid);
    module.exports = exports;
    let wrapped = puer.evalScript(
        // Wrap the script in the same way NodeJS does it. It is important since IDEs (VSCode) will use this wrapper pattern
        // to enable stepping through original source in-place.
        "(function (exports, require, module, __filename, __dirname) { " + script + "\n});", 
        debugPath
    )
    wrapped(exports, puer.genRequire(fullDirInJs), module, fullPathInJs, fullDirInJs)
    return module.exports;
}

function genRequire(requiringDir) {
    let localModuleCache = Object.create(null);
    function require(moduleName) {
        moduleName = moduleName.startsWith('./') ? moduleName.substr(2) : moduleName;
        if (moduleName in localModuleCache) return localModuleCache[moduleName].exports;
        if (moduleName in buildinModule) return buildinModule[moduleName];
        
        let fullPath = puer.searchModule(requiringDir, moduleName);
        if (!fullPath) {
            try {
                return nodeRequire(moduleName);
                
            } catch(e) {
                throw new Error("can not find " + moduleName);
            }
        }

        let key = fullPath;
        if (key in moduleCache) {
            let entry = moduleCache[key];
            if (entry.loaded) {
                localModuleCache[moduleName] = entry.module;
            }
            return entry.module.exports;
        }
        
        let {content, debugPath} = puer.loadFile(fullPath);
        const script = content;

        let m = {"exports":{}};
        let entry = { module: m, loaded: false };
        localModuleCache[moduleName] = m;
        moduleCache[key] = entry;
        let sid = addModule(m);
        try {
            if (fullPath.endsWith(".json")) {
                let packageConfigure = JSON.parse(script);
                if (fullPath.endsWith("package.json") && packageConfigure.main) {
                    let fullDirInJs = (fullPath.indexOf('/') != -1) ? fullPath.substring(0, fullPath.lastIndexOf("/")) : fullPath.substring(0, fullPath.lastIndexOf("\\")).replace(/\\/g, '\\\\');
                    let tmpRequire = genRequire(fullDirInJs);
                    m.exports = tmpRequire(packageConfigure.main);
                } else {
                    m.exports = packageConfigure;
                }
            } else {
                executeModule(fullPath, script, debugPath, sid);
            }
            let exports = m.exports;
            entry.loaded = true;
            return exports;
        } catch(e) {
            if (localModuleCache[moduleName] === m) {
                delete localModuleCache[moduleName];
            }
            if (moduleCache[key] === entry) {
                delete moduleCache[key];
            }
            throw e;
        } finally {
            tmpModuleStorage[sid] = undefined;
        }
    }
    require.clearModuleCache = () => {
        localModuleCache = Object.create(null);
    }

    return require;
}

function registerBuildinModule(name, module) {
    buildinModule[name] = module;
}

registerBuildinModule("puerts", puer)

puer.genRequire = genRequire;

puer.getModuleBySID = getModuleBySID;

puer.registerBuildinModule = registerBuildinModule;

global.nodeRequire = global.nodeRequire || global.require;
puer.require = global.require = genRequire("");

function clearModuleCache () {
    tmpModuleStorage = [];
    moduleCache = Object.create(null);
    global.require.clearModuleCache();
}
global.clearModuleCache = clearModuleCache;

registerBuildinModule("csharp", CS);
registerBuildinModule("puer", puer);
registerBuildinModule("puerts", puer);