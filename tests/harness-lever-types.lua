-- Keep a checked cleanup signature available in a long-running game session.
local ffi = require("ffi")
local pattern = string.char(0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B)
local module_base = 0x10000
local readable = pattern
local kernel = {
    TFPL_GetCurrentProcess = function() return true end,
    TFPL_GetModuleHandleA = function() return module_base end,
    TFPL_ReadProcessMemory = function(_, _, scratch, count, got)
        assert(count == #readable)
        ffi.copy(scratch, readable, count)
        got[0] = count
        return 1
    end,
}
package.loaded.ffi = setmetatable({
    load = function(name) assert(name == "kernel32"); return kernel end,
}, {__index=ffi})

-- Keep the real LuaJIT FFI parser and allocator. The stub only supplies
-- a platform module handle and readable bytes for the checked call.
local path = assert(arg[1])
assert(loadfile(path))()
local original = assert(TFP_LEVERS)
local signature = "void (*)(void *, uint32_t)"
local function probe()
    return ffi.typeof("struct { int harness_ffi_limits_probe; }")
end
local reserve
for _=1, 70000 do
    reserve = pcall(probe)
    if not reserve then break end
end
assert(not reserve, "The stress fixture did not fill LuaJIT's C type table")
assert(not pcall(ffi.typeof, signature), "A fresh prototype unexpectedly fit")
assert(type(TFP_LEVERS.native("REMOVE", signature)) == "cdata",
       "The cleanup signature was unavailable at the end of the session")
module_base = 0x20000
local moved = TFP_LEVERS.native("REMOVE", signature)
assert(tonumber(ffi.cast("uintptr_t", moved)) == 0x20100)
readable = string.char(0) .. pattern:sub(2)
local accepted, error_text = pcall(TFP_LEVERS.native, "REMOVE", signature)
assert(not accepted and error_text:find("differs from the reviewed pattern", 1, true))
assert(TFP_LEVERS == original)

local file = assert(io.open(path, "rb"))
local kernel_source = file:read("*a")
file:close()
local upgraded_source, versions = kernel_source:gsub('local VERSION="[^"]+"', 'local VERSION="upgraded"', 1)
assert(versions == 1)
local upgraded = assert(loadstring(upgraded_source))
upgraded()
assert(TFP_LEVERS ~= original and TFP_LEVERS.version == "upgraded")
assert(TFP_LEVERS.types == original.types)
readable = pattern
assert(type(TFP_LEVERS.native("REMOVE", signature)) == "cdata")

-- An old kernel with no reservation cannot be upgraded after exhaustion.
-- The failed upgrade must leave its published state available.
local published, cached_types = TFP_LEVERS, TFP_LEVERS.types
published.types = {}
local again = assert(loadstring((upgraded_source:gsub('local VERSION="upgraded"', 'local VERSION="late"', 1))))
local loaded, failure = pcall(again)
published.types = cached_types
assert(not loaded and failure:find("cannot reserve the equipment cleanup signature", 1, true))
assert(TFP_LEVERS == published)
