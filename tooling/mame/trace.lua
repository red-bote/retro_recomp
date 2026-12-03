-- MAME runtime tracing (tooling/mame/SPEC-trace.md T1-T4). Loaded with
-- -autoboot_script; configuration from the Lua file named by TRACE_CONFIG
-- (written by trace.py):
--   return { mode = "watch"|"cov", out = "<log path>",
--            cpus = { {name="cpu0", tag=":maincpu", rom={0x0000,0x3fff}}, ... },
--            watch = { {cpu="cpu0", rw="w", s=0x900e, e=0x900e, v=nil}, ... },
--            inputs = { {port=":IN1", mask=0x10, on=300, off=305}, ... },  (T7)
--            pokes = { {cpu="cpu0", a=0x83f8, d={0,0}, at=2000}, ... },     (T9)
--            reads = { {cpu="cpu1", a=0x10df, andm=0xff, orm=0, tog=0x10, on=0, off=9999}, ... } }  (T11)
-- Output lines (hex):
--   watch: W <frame> <cpu> <pc> <r|w> <addr> <data>
--   T11:   O <cpu> <addr> <rules>   (read override installed; altered run)
--   cov:   X <cpu> <addr> <pc>         (read within 4 bytes of the instruction start:
--                                        fetch candidate; trace.py decides by instruction length)
--          R <cpu> <addr> <pc> <count> (data read)

local cfg = dofile(os.getenv("TRACE_CONFIG"))
local machine = manager.machine
local out = assert(io.open(cfg.out, "w"))
local taps = {}
local screen = machine.screens[":screen"]

local function frame()
  return screen and screen:frame_number() or 0
end

local cpus = {}
for _, c in ipairs(cfg.cpus) do
  local dev = machine.devices[c.tag]
  assert(dev, "no device " .. c.tag)
  cpus[c.name] = { dev = dev, space = dev.spaces["program"], pcstate = dev.state["CURPC"], rom = c.rom }
end

-- T11: read overrides, installed before the watch taps
do
  local byaddr, order = {}, {}
  for _, r in ipairs(cfg.reads or {}) do
    local k = r.cpu .. ":" .. r.a
    if not byaddr[k] then byaddr[k] = { cpu = r.cpu, a = r.a, rules = {}, n = 0 }; order[#order + 1] = k end
    table.insert(byaddr[k].rules, r)
  end
  for _, k in ipairs(order) do
    local o = byaddr[k]
    local c = assert(cpus[o.cpu], "unknown cpu " .. o.cpu)
    taps[#taps + 1] = c.space:install_read_tap(o.a, o.a, "trace_ovr", function(off, data, mask)
      local fr, hit = frame(), false
      for _, r in ipairs(o.rules) do
        if fr >= r.on and fr < r.off then
          data = (data & r.andm) | r.orm
          if r.tog ~= 0 then
            hit = true
            if o.n % 2 == 1 then data = data ~ r.tog end
          end
        end
      end
      if hit then o.n = o.n + 1 end
      return data
    end)
    out:write(string.format("O %s %04x %d\n", o.cpu, o.a, #o.rules))
  end
end

if cfg.mode == "watch" then
  for _, w in ipairs(cfg.watch) do
    local c = assert(cpus[w.cpu], "unknown cpu " .. w.cpu)
    local function hook(kind)
      return function(off, data, mask)
        if (w.v == nil or data == w.v) and frame() >= (cfg.after or 0) then
          out:write(string.format("W %d %s %04x %s %04x %02x\n",
            frame(), w.cpu, c.pcstate.value, kind, off, data))
        end
      end
    end
    if w.rw:find("r") then
      taps[#taps + 1] = c.space:install_read_tap(w.s, w.e, "trace_r", hook("r"))
    end
    if w.rw:find("w") then
      taps[#taps + 1] = c.space:install_write_tap(w.s, w.e, "trace_w", hook("w"))
    end
  end
elseif cfg.mode == "cov" then
  local fetch, data = {}, {}
  for name, c in pairs(cpus) do
    local f, d = {}, {}
    fetch[name], data[name] = f, d
    local pcs = c.pcstate
    taps[#taps + 1] = c.space:install_read_tap(c.rom[1], c.rom[2], "trace_cov", function(off, v, mask)
      local pc = pcs.value
      if off >= pc and off < pc + 4 then
        f[off * 65536 + pc] = true
      else
        local k = off * 65536 + pc
        d[k] = (d[k] or 0) + 1
      end
    end)
  end
  cfg.finish = function()
    for name, f in pairs(fetch) do
      for k in pairs(f) do out:write(string.format("X %s %04x %04x\n", name, k // 65536, k % 65536)) end
      for k, n in pairs(data[name]) do
        out:write(string.format("R %s %04x %04x %d\n", name, k // 65536, k % 65536, n))
      end
    end
  end
else
  error("TRACE mode must be watch or cov")
end

-- T7: scripted inputs, pressed for frames [on, off)
local presses = {}
for _, p in ipairs(cfg.inputs or {}) do
  local port = assert(machine.ioport.ports[p.port], "no port " .. p.port)
  local field
  for _, f in pairs(port.fields) do
    if f.mask == p.mask then field = f end
  end
  assert(field, string.format("no field %s 0x%02x", p.port, p.mask))
  presses[#presses + 1] = { field = field, on = p.on, off = p.off, down = false }
end
-- T9: memory writes at a frame
local pokes = {}
for _, p in ipairs(cfg.pokes or {}) do
  pokes[#pokes + 1] = { space = assert(cpus[p.cpu], "unknown cpu " .. p.cpu).space, a = p.a, d = p.d, at = p.at, done = false }
end
if #presses > 0 or #pokes > 0 then
  local function step()
    local fr = frame()
    for _, p in ipairs(pokes) do
      if not p.done and fr >= p.at then
        for i, b in ipairs(p.d) do p.space:write_u8(p.a + i - 1, b) end
        p.done = true
        out:write(string.format("P %d %04x %d\n", fr, p.a, #p.d))
      end
    end
    for _, p in ipairs(presses) do
      local want = fr >= p.on and fr < p.off
      if want ~= p.down then
        if want then p.field:set_value(1) else p.field:clear_value() end
        p.down = want
      end
    end
  end
  if emu.add_machine_frame_notifier then
    frame_sub = emu.add_machine_frame_notifier(step)
  else
    emu.register_frame_done(step)
  end
end

local function stop()
  for _, t in ipairs(taps) do t:remove() end
  taps = {}
  if cfg.finish then cfg.finish() end
  out:close()
end

if emu.add_machine_stop_notifier then
  stop_sub = emu.add_machine_stop_notifier(stop)
else
  emu.register_stop(stop)
end
