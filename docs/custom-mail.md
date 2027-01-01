# Connect a custom mail server

Choose **Other mailbox** on the welcome screen or under **Avatar → Add account**. This option connects an existing mailbox directly to Boltmail. Ask your mail host for an IMAP and SMTP login. Use a device-specific app password if available.

## Mail

1. Enter your complete email address and app password.
2. Choose **Find servers** to look up published IMAP and SMTP settings over HTTPS. Only your email domain is needed. Check both server names before connecting. Enter your host’s actual settings if they differ. Include the port after the hostname.
3. Open **Advanced settings** if the incoming or outgoing username differs from the email address. Enter a separate outgoing password if needed. Leave it empty to use the same password for both services.
4. Choose **Connect account**. Boltmail verifies both incoming and outgoing authentication. It does not send a test email.

| Service | Example with immediate TLS | Alternative with required STARTTLS |
| --- | --- | --- |
| Incoming IMAP | `imap.example.com:993` | `imap.example.com:143` |
| Outgoing SMTP | `smtp.example.com:465` | `smtp.example.com:587` |

For custom ports, use immediate TLS. The operating system must trust the certificate and it must match the server name. Fix the certificate or server name if validation fails. See [encrypted email submission and access](https://www.rfc-editor.org/rfc/rfc8314.html).

### Nightmail

Use **SMTP & IMAP → Inbox IMAP & SMTP** to generate an app password with both protocols for a permanent mailbox. Review [Nightmail’s password and retention rules](https://github.com/anomalyco/nightmail/blob/HEAD/docs/keys.md) before generating the first password. Hosted Nightmail uses `imap.nightmail.dev:993` and `smtp.nightmail.dev:465` with the full mailbox address. A self-hosted installation needs its gateway enabled. Use its own published hosts. Send-only API credentials cannot sync an inbox.

## Calendars and contacts

Enter the full HTTPS URL of a calendar collection (CalDAV) or address book collection (CardDAV) under **Advanced settings**. Use only services you trust with this mailbox’s username and password. A server homepage or an exported ICS file is not a collection URL.

- A calendar might use `https://dav.example.com/calendars/alex/personal/`.
- An address book might use `https://dav.example.com/addressbooks/alex/contacts/`.
- If you leave CalDAV blank, **On this device** stores personal appointments locally while account caching is enabled. Sign-out or clearing local data can erase these events. A local calendar cannot send invitations.

## Troubleshooting

If incoming mail works but outgoing mail fails, check SMTP authorization, the port and the SMTP username. If the server requires OAuth, choose the dedicated Google or Microsoft option where available. To reconnect with an updated password, open account settings and manage the connection.

[Switch between accounts](accounts.md) · [Microsoft setup](outlook.md)
