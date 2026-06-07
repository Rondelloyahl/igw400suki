// ============================================================
//  server.js — Puente Serial USB ↔ WebSocket
//  INSTALACIÓN (una sola vez): npm install serialport ws
//  USO: node server.js
//  Luego abrir http://localhost:3000
// ============================================================

const { SerialPort }      = require('serialport');
const { ReadlineParser }  = require('@serialport/parser-readline');
const WebSocket           = require('ws');
const http                = require('http');
const fs                  = require('fs');
const path                = require('path');

// ── CAMBIA ESTO al puerto COM de tu V2 ──────────────────────
const SERIAL_PORT = 'COM5';   // ← ajusta según tu PC
const BAUD_RATE   = 115200;
const WS_PORT     = 3000;

// ── Carpeta y archivo de registro ───────────────────────────
const LOG_DIR  = path.join(__dirname, 'registros');
const LOG_FILE = path.join(LOG_DIR, 'mensajes.txt');

// Crear carpeta si no existe
if (!fs.existsSync(LOG_DIR)) {
  fs.mkdirSync(LOG_DIR);
  console.log('[LOG] Carpeta "registros" creada');
}

// Obtener timestamp legible: DD/MM/AAAA HH:MM:SS
function getTimestamp() {
  const now = new Date();
  const pad = n => String(n).padStart(2, '0');
  return `${pad(now.getDate())}/${pad(now.getMonth()+1)}/${now.getFullYear()} ` +
         `${pad(now.getHours())}:${pad(now.getMinutes())}:${pad(now.getSeconds())}`;
}

// Escribir una línea al archivo de registro
function logMessage(origen, contenido, rssi) {
  let linea = `[${getTimestamp()}] ${origen}: ${contenido}`;
  if (rssi !== undefined) linea += `  (RSSI: ${rssi} dBm)`;
  linea += '\n';

  fs.appendFile(LOG_FILE, linea, err => {
    if (err) console.error('[LOG] Error al escribir:', err.message);
    else console.log(`[LOG] Guardado → ${linea.trim()}`);
  });
}

// Escribir separador al iniciar sesión
function logSessionStart() {
  const sep = `\n${'═'.repeat(60)}\n` +
              `  SESIÓN INICIADA: ${getTimestamp()}\n` +
              `${'═'.repeat(60)}\n`;
  fs.appendFile(LOG_FILE, sep, err => {
    if (err) console.error('[LOG] Error al escribir sesión:', err.message);
  });
}

// Parser para extraer contenido de las líneas MSG|...|rssi
function parseMsgLine(line) {
  if (!line.startsWith('MSG|')) return null;
  const parts = line.split('|');
  if (parts.length < 3) return null;
  const contenido = parts[1].trim();
  const rssi      = parseInt(parts[2]);
  if (!contenido) return null;
  return { contenido, rssi };
}

// ── Servidor HTTP — sirve index.html ────────────────────────
const httpServer = http.createServer((req, res) => {
  const filePath = path.join(__dirname, req.url === '/' ? 'index.html' : req.url);
  const ext = path.extname(filePath);
  const mime = { '.html':'text/html', '.js':'application/javascript', '.css':'text/css' };
  fs.readFile(filePath, (err, data) => {
    if (err) { res.writeHead(404); res.end('Not found'); return; }
    res.writeHead(200, { 'Content-Type': mime[ext] || 'text/plain' });
    res.end(data);
  });
});

// ── WebSocket ────────────────────────────────────────────────
const wss = new WebSocket.Server({ server: httpServer });

function broadcast(obj) {
  const msg = JSON.stringify(obj);
  wss.clients.forEach(c => { if (c.readyState === WebSocket.OPEN) c.send(msg); });
}

// ── Serial ───────────────────────────────────────────────────
let port   = null;
let parser = null;

function connectSerial() {
  console.log(`[Serial] Conectando a ${SERIAL_PORT} @ ${BAUD_RATE}...`);

  port = new SerialPort({ path: SERIAL_PORT, baudRate: BAUD_RATE, autoOpen: false });
  parser = port.pipe(new ReadlineParser({ delimiter: '\n', encoding: 'utf8' }));

  port.open(err => {
    if (err) {
      console.error(`[Serial] Error: ${err.message}`);
      console.log('[Serial] Reintentando en 3s...');
      setTimeout(connectSerial, 3000);
      return;
    }
    console.log(`[Serial] ✓ Conectado a ${SERIAL_PORT}`);
    broadcast({ type: 'status', data: 'connected' });
  });

  parser.on('data', line => {
    const trimmed = line.replace(/\r/g, '').trim();
    if (!trimmed) return;

    console.log(`[Serial→WS] ${trimmed}`);
    broadcast({ type: 'serial', data: trimmed });

    // Guardar en registro si es un mensaje del V1
    const parsed = parseMsgLine(trimmed);
    if (parsed) {
      if (parsed.contenido.startsWith('GPS:')) {
        logMessage('CAMPO (GPS)', parsed.contenido, parsed.rssi);
      } else {
        logMessage('CAMPO (V1)', parsed.contenido, parsed.rssi);
      }
    }
  });

  port.on('close', () => {
    console.warn('[Serial] Puerto cerrado. Reintentando...');
    broadcast({ type: 'status', data: 'disconnected' });
    setTimeout(connectSerial, 3000);
  });

  port.on('error', err => {
    console.error(`[Serial] Error: ${err.message}`);
  });
}

// ── Mensajes del navegador → Serial → V2 ────────────────────
wss.on('connection', ws => {
  console.log('[WS] Navegador conectado');

  // Informar estado actual
  const status = port && port.isOpen ? 'connected' : 'disconnected';
  ws.send(JSON.stringify({ type: 'status', data: status }));

  ws.on('message', raw => {
    const msg = raw.toString().trim();
    if (!msg) return;

    console.log(`[WS→Serial] Enviando: "${msg}"`);

    if (!port || !port.isOpen) {
      console.error('[Serial] Puerto no disponible');
      ws.send(JSON.stringify({ type: 'error', data: 'Puerto serial no disponible' }));
      return;
    }

    // Enviar al V2 con \n al final
    const toSend = msg + '\n';
    port.write(toSend, err => {
      if (err) {
        console.error(`[Serial] Error al escribir: ${err.message}`);
        ws.send(JSON.stringify({ type: 'error', data: 'Error al escribir en Serial' }));
        return;
      }
      port.drain(err2 => {
        if (err2) console.error(`[Serial] Error drain: ${err2.message}`);
        else {
          console.log(`[WS→Serial] OK, enviado: "${msg}"`);
          // Guardar mensaje enviado desde la base en el registro
          logMessage('BASE (V2)', msg);
        }
      });
    });
  });

  ws.on('close', () => console.log('[WS] Navegador desconectado'));
});

// ── Arrancar ─────────────────────────────────────────────────
httpServer.listen(WS_PORT, () => {
  console.log('════════════════════════════════════════');
  console.log(`  Central de Rescate`);
  console.log(`  http://localhost:${WS_PORT}`);
  console.log(`  Registro: ${LOG_FILE}`);
  console.log('════════════════════════════════════════');
  logSessionStart();
});

connectSerial();
