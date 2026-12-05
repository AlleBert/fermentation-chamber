// The dashboard's broker, in one place.
//
// The device reads its broker from NVS (net_cfg) with the compiled fallback;
// the browser has no such store, so the constant lives here. EMQX Cloud
// serverless (eu-central-1). The secure WebSocket listener is 8084 with path
// /mqtt -- that port belongs to MqttContext, which builds the URL, because it
// is a transport detail and every caller only ever supplies the host.
//
// Broker migrations used to be a two-file hunt (ConnectionSettings hardcoded
// one host, a stale comment defended another port). Never again: import this.
export const BROKER_HOST = 'o18a6127.aka.eu-central-1.emqxsl.com';
