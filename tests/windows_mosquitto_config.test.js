"use strict";

const test = require("node:test");
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");

const config = fs.readFileSync(path.join(__dirname, "..", "server", "mosquitto.windows.conf"), "utf8");
const env = fs.readFileSync(path.join(__dirname, "..", "server", ".env.example"), "utf8");

test("Windows Mosquitto config enables Dynamic Security globally for all LAN listeners", () => {
  assert.match(config, /^per_listener_settings false$/m);
  assert.match(config, /^plugin "C:\/Program Files\/mosquitto\/mosquitto_dynamic_security\.dll"$/m);
  assert.match(config, /^plugin_opt_config_file C:\/ProgramData\/mosquitto\/dynamic-security\.json$/m);
  assert.match(config, /^listener @MQTT_PORT@ 0\.0\.0\.0$/m);
  assert.match(config, /^listener @WS_PORT@ 0\.0\.0\.0$/m);
  assert.match(config, /^protocol websockets$/m);
  assert.match(config, /^allow_anonymous false$/m);
  assert.doesNotMatch(config, /^cafile\s|^certfile\s|^keyfile\s/m);
});

test("LAN environment template exposes API and browser broker on the host LAN interface", () => {
  assert.match(env, /^BROKER_PROVIDER=mosquitto-dynsec$/m);
  assert.match(env, /^API_HOST=0\.0\.0\.0$/m);
  assert.match(env, /^MQTT_WS_PORT=8083$/m);
  assert.match(env, /^MQTT_WS_TLS=false$/m);
  assert.match(env, /^DYNSEC_URL=mqtt:\/\/127\.0\.0\.1:1883$/m);
  assert.doesNotMatch(env, /EMQX_API_|emqx-cloud/i);
});


const launcher = fs.readFileSync(path.join(__dirname, "..", "server", "start-lan.ps1"), "utf8");
test("Windows LAN launcher checks elevation, physical LAN adapters, private firewall and service readiness", () => {
  assert.match(launcher, /Test-Administrator/);
  assert.match(launcher, /Get-NetAdapter -Physical/);
  assert.match(launcher, /LanInterfaceAlias/);
  assert.match(launcher, /Add-PrivateFirewallRules/);
  assert.match(launcher, /-Profile Private/);
  assert.match(launcher, /Wait-TcpPort/);
  assert.match(launcher, /ZeroFreeBSTR/);
  assert.doesNotMatch(launcher, /\$WebProcess-and-not|\$BrokerProcess-and-not/);
});
