/*
 * THE WARRR 1.26 - Frida helper (optional, for rooted devices or Frida-gadget builds)
 * The statically patched APK already applies the anti-cheat + menu patches below.
 * This script can apply the same patches at runtime and adds a small stealth RPC.
 *
 * Honest limit: no client patch can stop other clients from observing obvious
 * cheats (flying/aimbot/spawning) or manually reporting them through EOS/P2P.
 * This helper suppresses local checks/telemetry and can hide spawned-entity
 * network broadcasts from peers.
 */
'use strict';

const MOD = 'libil2cpp.so';

const OFFS = {
  // FairPlay
  'FairPlay::get_Failed':          0x1989630,
  'FairPlay::get_Elsewhere':       0x1989754,
  'FairPlay::get_Checked':         0x1989878,
  'FairPlay::Update':              0x1989bc0,
  'FairPlay::OnApplicationPause':  0x19905c8,
  // GameCheck
  'GameCheck::get_Done':           0x1993118,
  'GameCheck::get_Over':           0x1993178,
  'GameCheck::get_Bad':            0x1993230,
  'GameCheck::get_Unsure':         0x19932e4,
  'GameCheck::Begin':              0x1993808,
  '<CheckGame>d__97::MoveNext':    0x193e710,
  // Built-in staff/dev menu gates
  'SessionRules::get_Unlocked':    0x19cb418,
  'SessionRules::get_Allowed':     0x19cb50c,
  'SessionRules::IsMod':           0x19d209c,
  'SessionRules::IsDev':           0x19d32c4,
  'SessionRules::IsTrial':         0x19d333c,
  'SessionRules::Barred':          0x19d37a0,
  'SessionRules::Blocked':         0x19d569c,
  'SessionRules::TryUnlock':       0x19d55cc,
  // Local report/mod telemetry suppression
  'Reports::Submit':               0x19bd3e0,
  'Reports::Tell':                 0x19bf144,
  'Postbox::Post':                 0x19b2408,
  // Network broadcasters for spawned entities (optional spawn stealth)
  'MimicBot::SendState':           0x18aa3dc,
  'Drones::SendState':             0x18e453c,
  'WarNet::SendLoose':             0x19733a0,
  'WarNet::SendEquip':             0x196f688,
  // Spawn helper (experimental; runs on main thread)
  'MimicBot::get_Instance':        0x18a5f6c,
  'MimicBot::Spawn':               0x18a8288,
  'PlayerNetwork::Update':         0x19a9aa8,
};

const PATCHES = {
  // bool/void clean values
  'FairPlay::get_Failed':          'ret0',
  'FairPlay::get_Elsewhere':       'ret0',
  'FairPlay::get_Checked':         'ret1',
  'FairPlay::Update':              'retv',
  'FairPlay::OnApplicationPause':  'retv',
  'GameCheck::get_Done':           'ret1',
  'GameCheck::get_Over':           'ret1',
  'GameCheck::get_Bad':            'ret0',
  'GameCheck::get_Unsure':         'ret0',
  'GameCheck::Begin':              'retv',
  '<CheckGame>d__97::MoveNext':    'ret0',
  'SessionRules::get_Unlocked':    'ret1',
  'SessionRules::get_Allowed':     'ret1',
  'SessionRules::IsMod':           'ret1',
  'SessionRules::IsDev':           'ret1',
  'SessionRules::IsTrial':         'ret1',
  'SessionRules::Barred':          'ret0',
  'SessionRules::Blocked':         'ret0',
  'SessionRules::TryUnlock':       'ret1',
  'Reports::Submit':               'retv',
  'Reports::Tell':                 'retv',
  'Postbox::Post':                 'retv',
};

const SPAWN_BROADCASTS = [
  'MimicBot::SendState',
  'Drones::SendState',
  'WarNet::SendLoose',
  'WarNet::SendEquip',
];

function stubBytes(kind) {
  switch (kind) {
    case 'retv': return [0xc0, 0x03, 0x5f, 0xd6];                  // ret
    case 'ret0': return [0x00, 0x00, 0x80, 0x52, 0xc0, 0x03, 0x5f, 0xd6]; // mov w0,#0; ret
    case 'ret1': return [0x20, 0x00, 0x80, 0x52, 0xc0, 0x03, 0x5f, 0xd6]; // mov w0,#1; ret
  }
  throw new Error('bad stub kind: ' + kind);
}

let base = null;
const saved = Object.create(null); // name -> byte array
const applied = Object.create(null);

function patchAt(name, kind) {
  const addr = base.add(OFFS[name]);
  if (!saved[name]) saved[name] = new Uint8Array(addr.readByteArray(8));
  const bytes = stubBytes(kind);
  if (Memory.patchCode) {
    Memory.patchCode(addr, bytes.length, code => code.writeByteArray(bytes));
  } else {
    Memory.protect(addr, bytes.length, 'rwx');
    addr.writeByteArray(bytes);
  }
  applied[name] = kind;
}

function restoreAt(name) {
  const addr = base.add(OFFS[name]);
  const bytes = saved[name];
  if (!bytes) return;
  if (Memory.patchCode) {
    Memory.patchCode(addr, bytes.length, code => code.writeByteArray(Array.from(bytes)));
  } else {
    Memory.protect(addr, bytes.length, 'rwx');
    addr.writeByteArray(Array.from(bytes));
  }
  delete applied[name];
}

function applyStealth() {
  for (const [name, kind] of Object.entries(PATCHES)) patchAt(name, kind);
}

function setSpawnStealth(on) {
  for (const name of SPAWN_BROADCASTS) {
    if (on) patchAt(name, 'retv');
    else restoreAt(name);
  }
}

let mainQueue = [];
let draining = false;
function queueMain(fn) {
  mainQueue.push(fn);
}
function drainMain() {
  if (draining || mainQueue.length === 0) return;
  draining = true;
  try {
    const q = mainQueue; mainQueue = [];
    for (const fn of q) {
      try { fn(); } catch (e) { console.log('[mod] mainQueue error: ' + e); }
    }
  } finally {
    draining = false;
  }
}

function installMainThreadPump() {
  Interceptor.attach(base.add(OFFS['PlayerNetwork::Update']), {
    onEnter() { drainMain(); }
  });
}

function spawnMimic() {
  if (!base) return { ok: false, error: 'libil2cpp not ready' };
  queueMain(() => {
    try {
      const getInstance = new NativeFunction(base.add(OFFS['MimicBot::get_Instance']), 'pointer', []);
      const inst = getInstance();
      if (inst.isNull()) { console.log('[mod] MimicBot instance is null'); return; }
      const spawn = new NativeFunction(base.add(OFFS['MimicBot::Spawn']), 'int', ['pointer']);
      const r = spawn(inst);
      console.log('[mod] MimicBot::Spawn -> ' + r);
    } catch (e) {
      console.log('[mod] spawnMimic error: ' + e);
    }
  });
  return { ok: true, queued: true };
}

function init() {
  base = Module.findBaseAddress(MOD);
  if (!base) return false;
  console.log('[mod] ' + MOD + ' base = ' + base);
  applyStealth();
  setSpawnStealth(true);           // hide spawned Mimic/Drones + loose gear from peers
  installMainThreadPump();
  console.log('[mod] stealth patches installed');
  return true;
}

// Wait for libil2cpp.so if the script runs before Unity loads it.
if (!init()) {
  const timer = setInterval(() => {
    if (init()) clearInterval(timer);
  }, 100);
}

rpc.exports = {
  status() {
    return {
      ready: !!base,
      base: base ? base.toString() : null,
      applied: Object.keys(applied),
      queued: mainQueue.length,
    };
  },
  setSpawnStealth(on) {
    if (!base) return { ok: false, error: 'not ready' };
    setSpawnStealth(!!on);
    return { ok: true, spawnStealth: !!on };
  },
  spawnMimic() { return spawnMimic(); },
  drain() { if (!base) return { ok: false }; queueMain(() => {}); return { ok: true }; },
};
