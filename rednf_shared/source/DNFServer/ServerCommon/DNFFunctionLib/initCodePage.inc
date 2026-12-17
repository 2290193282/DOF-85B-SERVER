void CodePage::initCodePage() {
    // CN import profile: match the existing df_game_r CodePage boundary.
    // Source files remain UTF-8; client/PVF text bytes are CP936/GBK.
    // Database and inter-service UTF-8 conversion boundaries are retained.
    // This regional adaptation intentionally differs from the Taiwan ORIG,
    // including when remake_verify selects a historical ABI toolchain.
    gClientEncoding = "GBK";
    gScriptEncoding = "GBK";
    gDatabaseEncoding = "UTF-8";
}
