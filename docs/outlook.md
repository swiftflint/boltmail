# Connect Outlook and Microsoft 365

Use **Microsoft** for an Outlook.com address or an Exchange Online mailbox. The desktop app uses Microsoft Graph with the signed-in user’s delegated permissions. Work and school tenants can require administrator approval.

## Register your desktop client

1. Open [Microsoft Entra](https://entra.microsoft.com/) and go to **App registrations → New registration**. Name the app so you recognize it on the consent screen.
2. Select the audience that includes both **accounts in any organizational directory** and **personal Microsoft accounts**. Choose **Register**. Ask your administrator for a client ID if you cannot register an application.
3. Under **Authentication**, add **Mobile and desktop applications**. Enter `http://localhost` and save. The browser redirects to a temporary local port. Follow Microsoft’s [desktop configuration](https://learn.microsoft.com/en-us/entra/identity-platform/scenario-desktop-app-configuration) and [loopback redirect guidance](https://learn.microsoft.com/en-us/entra/identity-platform/reply-url#localhost-exceptions). Leave the client secret empty.
4. Open **API permissions → Add a permission → Microsoft Graph → Delegated permissions**. Select the permissions below and save. Use the [Microsoft permission reference](https://learn.microsoft.com/en-us/graph/permissions-reference) when reviewing access.

| Permission | Use |
| --- | --- |
| `offline_access` | Renew access after restarting |
| `User.Read` | Verify the signed-in mailbox |
| `Mail.ReadWrite` | Index and update messages, folders and drafts |
| `Mail.Send` | Submit approved messages |
| `Calendars.ReadWrite` | Sync calendars, manage events and respond to invitations |
| `Contacts.Read` | Suggest recipients from your saved contacts |

## Sign in

From Overview, copy **Application (client) ID**. Choose **Microsoft** at launch or from **Avatar → Add account**. Paste the client ID, select **Continue**, then check the account and approve the permissions in your browser. Use your Microsoft password only on Microsoft’s sign-in page.

For a redirect mismatch, check that you chose the desktop platform and registered `http://localhost` without a fixed port. For consent errors, contact the tenant administrator. An on-premises Exchange server with IMAP enabled can instead use [Other mailbox](custom-mail.md) if it supports password-based connections.

[Switch between accounts](accounts.md) · [Google setup](google-setup.md)
