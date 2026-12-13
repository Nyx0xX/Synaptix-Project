import type { CleanReport, ClientProfile, DoctorReport, ModFlags, SavedAccountsDto, TotpSetupReply } from '../types/ipc';

const MOCK_SVG =
  '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 25 25" shape-rendering="crispEdges"><rect width="25" height="25" fill="#fff"/><path fill="#000" d="M2,2h7v7h-7zM16,2h7v7h-7zM2,16h7v7h-7z"/></svg>';

const wait = (ms: number) => new Promise((r) => setTimeout(r, ms));

export async function mockV5(cmd: string, args?: Record<string, unknown>): Promise<unknown> {
  switch (cmd) {
    case 'list_saved_accounts': {
      const list = JSON.parse(localStorage.getItem('mockAccounts') ?? '[]') as string[];
      const active = localStorage.getItem('mockSavedAccount');
      return { active, accounts: list.length ? list : active ? [active] : [] } satisfies SavedAccountsDto;
    }
    case 'remove_saved_account': {
      const acc = String(args?.account ?? '');
      const next = (JSON.parse(localStorage.getItem('mockAccounts') ?? '[]') as string[]).filter(
        (a) => a.toLowerCase() !== acc.toLowerCase(),
      );
      localStorage.setItem('mockAccounts', JSON.stringify(next));
      if (localStorage.getItem('mockSavedAccount')?.toLowerCase() === acc.toLowerCase()) {
        if (next[0]) localStorage.setItem('mockSavedAccount', next[0]);
        else localStorage.removeItem('mockSavedAccount');
      }
      return { active: next[0] ?? null, accounts: next } satisfies SavedAccountsDto;
    }
    case 'get_synaptix_profile':
      return {
        accountSerial: 1,
        accountId: localStorage.getItem('mockSavedAccount') ?? 'tester',
        email: 'player@synaptix.local',
        emailVerified: true,
        birthDate: '1998-05-12',
        totpEnabled: false,
        billingType: 1,
        cashBalance: 12500,
      } satisfies ClientProfile;
    case 'setup_synaptix_2fa':
      await wait(300);
      return { secret: 'JBSWY3DPEHPK3PXP', otpauthUri: 'otpauth://totp/SynaptixRF:tester?secret=JBSWY3DPEHPK3PXP', qrSvg: MOCK_SVG } satisfies TotpSetupReply;
    case 'confirm_synaptix_2fa':
      await wait(300);
      return ['ABCD-1234', 'EFGH-5678', 'IJKL-9012', 'MNOP-3456', 'QRST-7890', 'UVWX-1122', 'YZAB-3344', 'CDEF-5566'];
    case 'disable_synaptix_2fa':
    case 'send_synaptix_email_verify':
    case 'request_synaptix_email_change':
      await wait(300);
      return null;
    case 'confirm_synaptix_email_change':
      await wait(300);
      return 'updated@synaptix.local';
    case 'set_synaptix_birthday':
      await wait(300);
      return String(args?.birthDate ?? '2000-01-01');
    case 'load_mod_flags':
      return JSON.parse(
        localStorage.getItem('mockMods') ?? '{"skipUpgradeAnim":false,"viewRangeDots":false,"fontFix":true,"windowResize":false,"d3d11Renderer":true,"warMulticore":false}',
      ) satisfies ModFlags;
    case 'save_mod_flags':
      localStorage.setItem('mockMods', JSON.stringify(args?.flags));
      return args?.flags;
    case 'run_client_doctor':
      await wait(250);
      return {
        rfBinPresent: true,
        rfBinLaa: true,
        detectedBins: ['Reforged Faith Online.bin', 'RF_Online.bin'],
        laaMissingBins: [],
        synaptixDllPresent: true,
        avQuarantineSuspected: false,
        nextgenX64Present: true,
        serverReachable: true,
        cleanableFiles: 12,
        cleanableBytes: 420_000,
      } satisfies DoctorReport;
    case 'list_client_bins':
      return [
        { name: 'Reforged Faith Online.bin', arch: '64-bit', isX64: true },
        { name: 'RF_Online.bin', arch: '32-bit', isX64: false },
      ];
    case 'clean_client_logs':
      return { deletedFiles: 12, freedBytes: 420_000 } satisfies CleanReport;
    case 'open_game_folder':
    case 'window_hide_to_tray':
    case 'close_game_and_retry_patch':
      console.info(`[mock] ${cmd}`);
      return null;
    default:
      throw { code: 'ipc.unknownCommand', message: cmd };
  }
}
