import * as vscode from 'vscode';
import {
  LanguageClient,
  LanguageClientOptions,
  ServerOptions,
  State,
  TransportKind,
} from 'vscode-languageclient/node';

let client: LanguageClient | undefined;
let spawnWarningShown = false;

function stopClient(): Thenable<void> | undefined {
  // Stopping a client that never finished starting rejects; only stop a
  // running client and let a failed start clean up after itself.
  if (!client || client.state !== State.Running) {
    return undefined;
  }
  return client.stop();
}

function showSpawnWarningOnce(serverPath: string): void {
  if (spawnWarningShown) {
    return;
  }
  spawnWarningShown = true;
  void vscode.window.showWarningMessage(
    `dot.orchard: failed to start the language server '${serverPath}'. ` +
      `Make sure orchard-dot-lsp is on your PATH or set the 'orchardDotLsp.serverPath' setting.`,
  );
}

export function activate(context: vscode.ExtensionContext): void {
  const config = vscode.workspace.getConfiguration('orchardDotLsp');
  const serverPath = config.get<string>('serverPath', 'orchard-dot-lsp');
  const trace = config.get<string>('trace', 'off');

  const serverOptions: ServerOptions = {
    args: [],
    command: serverPath,
    transport: TransportKind.stdio,
  };

  const clientOptions: LanguageClientOptions = {
    documentSelector: [
      { language: 'orchard', scheme: 'file' },
      { language: 'orchard', scheme: 'untitled' },
    ],
    outputChannelName: 'dot.orchard',
    ...(trace !== 'off'
      ? { traceOutputChannel: vscode.window.createOutputChannel('dot.orchard trace') }
      : {}),
  };

  client = new LanguageClient('orchard-dot', 'dot.orchard', serverOptions, clientOptions);
  context.subscriptions.push({
    dispose: () => {
      void stopClient();
    },
  });
  client.start().catch(() => showSpawnWarningOnce(serverPath));
}

export function deactivate(): Thenable<void> | undefined {
  return stopClient();
}
