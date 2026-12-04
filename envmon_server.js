const http = require('http');
const dgram = require('dgram');
const os = require('os');

const PORT = 3000;
const DISCOVERY_PORT = 4323;

// Valores simulados que oscilan ligeramente para parecer reales
let env_temp = 24.5;
let env_hum = 45.0;
let env_press = 760.0;
let env_iaq = 50;

const server = http.createServer((req, res) => {
    // AmaneSer OS hace GET a /api/live
    if (req.method === 'GET' && req.url === '/api/live') {
        
        // Simular ligeras variaciones
        env_temp += (Math.random() - 0.5) * 0.2;
        env_hum += (Math.random() - 0.5) * 1.0;
        env_iaq = Math.floor(env_iaq + (Math.random() - 0.5) * 5);
        if (env_iaq < 0) env_iaq = 0;

        const data = {
            temp: env_temp.toFixed(1),
            hum: env_hum.toFixed(1),
            press_mmhg: env_press.toFixed(1),
            iaq: env_iaq.toString()
        };

        res.writeHead(200, { 'Content-Type': 'application/json' });
        res.end(JSON.stringify(data));
        
        console.log(`[Aire] Datos enviados: Temp=${data.temp}C Hum=${data.hum}% IAQ=${data.iaq}`);
    } else {
        res.writeHead(404);
        res.end('Not Found');
    }
});

server.listen(PORT, '0.0.0.0', () => {
    console.log(`[*] AmaneSer Envmon (Aire) Servidor simulado corriendo en el puerto ${PORT}...`);
    const interfaces = os.networkInterfaces();
    for (const entries of Object.values(interfaces)) {
        for (const entry of entries || []) {
            if (entry.family === 'IPv4' && !entry.internal) {
                console.log(`[*] EnvMon disponible en http://${entry.address}:${PORT}/api/live`);
            }
        }
    }
});

// El reloj ya no necesita conocer la IP del PC. Pregunta por broadcast y este
// servicio responde directamente al puerto de origen del dispositivo.
const discovery = dgram.createSocket('udp4');
discovery.on('message', (message, remote) => {
    if (message.toString().trim() !== 'AMANESER_ENVMON_DISCOVER') return;
    const response = Buffer.from(`AMANESER_ENVMON_READY|${PORT}`);
    discovery.send(response, remote.port, remote.address);
});
discovery.on('error', (error) => {
    console.error(`[Aire] Error de descubrimiento UDP: ${error.message}`);
});
discovery.bind(DISCOVERY_PORT, '0.0.0.0', () => {
    console.log(`[*] Descubrimiento automático activo en UDP ${DISCOVERY_PORT}.`);
});
