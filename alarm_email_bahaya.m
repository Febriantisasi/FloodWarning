% =====================================================================
% ALARM EMAIL OTOMATIS (dijalankan DI DALAM ThingSpeak, bukan di PC)
% Tempat: ThingSpeak > Apps > MATLAB Analysis > New > Blank > tempel kode ini
% Pemicu : ThingSpeak > Apps > React (cek tiap 10 menit / tiap data masuk)
% Email dikirim ke alamat email akun ThingSpeak kamu.
% =====================================================================

channelID   = ISI_CHANNEL_ID;                    % angka Channel ID (tanpa tanda kutip)
readAPIKey  = 'ISI_READ_API_KEY';                % kosongkan '' jika channel Public
alertApiKey = 'ISI_ALERTS_API_KEY';              % ThingSpeak > Account > My Profile > Alerts API Key

% Ambil 1 data terakhir: Field1 = tinggi air, Field2 = laju, Field3 = status
data = thingSpeakRead(channelID, 'Fields', [1 2 3], 'NumPoints', 1, 'ReadKey', readAPIKey);
tinggi = data(1); laju = data(2); status = data(3);

if status >= 2                                   % 2 = BAHAYA
    subjek = sprintf('[BAHAYA BANJIR] Tinggi air %.1f cm', tinggi);
    isi    = sprintf(['Status BAHAYA terdeteksi.\nTinggi air : %.1f cm\n' ...
                      'Laju kenaikan: %.2f cm/menit\nWaktu: %s\nSegera lakukan evakuasi/pengecekan.'], ...
                      tinggi, laju, datestr(now));
    opsi = weboptions('HeaderFields', {'ThingSpeak-Alerts-API-Key', alertApiKey}, ...
                      'MediaType', 'application/json');
    try
        webwrite('https://api.thingspeak.com/alerts/send', struct('subject', subjek, 'body', isi), opsi);
        disp('Email alarm terkirim.');
    catch err
        disp(['Gagal kirim alarm: ' err.message]);   % batas: beberapa email per jam (akun gratis)
    end
else
    disp('Status bukan BAHAYA, tidak ada email.');
end
