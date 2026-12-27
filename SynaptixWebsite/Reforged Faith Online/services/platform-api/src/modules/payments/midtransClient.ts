import crypto from 'node:crypto';
import type { PlatformEnvironment } from '../../configuration/environment.js';

export const MIDTRANS_SANDBOX_SNAP_JS_URL = 'https://app.sandbox.midtrans.com/snap/snap.js';
export const MIDTRANS_PROD_SNAP_JS_URL = 'https://app.midtrans.com/snap/snap.js';
const MIDTRANS_SANDBOX_SNAP_API_URL = 'https://app.sandbox.midtrans.com/snap/v1/transactions';
const MIDTRANS_PROD_SNAP_API_URL = 'https://app.midtrans.com/snap/v1/transactions';
const MIDTRANS_SANDBOX_CORE_API_URL = 'https://api.sandbox.midtrans.com/v2';
const MIDTRANS_PROD_CORE_API_URL = 'https://api.midtrans.com/v2';

const MIDTRANS_HTTP_TIMEOUT_MS = 10_000;

export interface MidtransSnapCreateInput {
  orderId: string;
  grossAmountIdr: number;
  packageId: string;
  packageName: string;
  customerUsername: string;
  customerEmail: string;
}

export interface MidtransSnapCreateResult {
  token: string;
  redirectUrl: string;
}

export interface MidtransCoreStatusResult {
  orderId: string;
  statusCode: string;
  grossAmount: string;
  transactionStatus: string;
  fraudStatus?: string;
  paymentType?: string;
  transactionId?: string;
  raw: Record<string, unknown>;
}

export interface IMidtransClient {
  readonly isProduction: boolean;
  readonly snapJsUrl: string;
  isConfigured(): boolean;
  createSnapTransaction(input: MidtransSnapCreateInput): Promise<MidtransSnapCreateResult>;
  getTransactionStatus(orderId: string): Promise<MidtransCoreStatusResult>;
  expireTransaction(orderId: string): Promise<MidtransCoreStatusResult>;
}

export class MidtransApiError extends Error {
  public readonly status: number;
  public readonly code: string;

  constructor(status: number, code: string, message: string) {
    super(message);
    this.name = 'MidtransApiError';
    this.status = status;
    this.code = code;
  }
}

/**
 * Verifies Midtrans webhook `signature_key` using constant-time SHA-512 comparison:
 * `SHA-512(order_id + status_code + gross_amount + secret)`.
 */
export function verifyMidtransSignature(params: {
  orderId: string;
  statusCode: string;
  grossAmount: string;
  signatureKey: string;
  secret: string;
}): boolean {
  const { orderId, statusCode, grossAmount, signatureKey, secret } = params;
  if (!orderId || !statusCode || !grossAmount || !signatureKey || !secret) {
    return false;
  }

  const normalizedProvided = signatureKey.trim().toLowerCase();
  if (!/^[a-f0-9]{128}$/.test(normalizedProvided)) {
    return false;
  }

  const expectedHex = crypto
    .createHash('sha512')
    .update(`${orderId}${statusCode}${grossAmount}${secret}`, 'utf8')
    .digest('hex');

  const expectedBuf = Buffer.from(expectedHex, 'hex');
  const providedBuf = Buffer.from(normalizedProvided, 'hex');
  if (expectedBuf.length !== providedBuf.length) {
    return false;
  }
  return crypto.timingSafeEqual(expectedBuf, providedBuf);
}

/**
 * Compares Midtrans string `gross_amount` (e.g. "10000.00" or "10000") against
 * the authoritative integer IDR amount with cent-level precision and strict format checks.
 */
export function isMatchingIdrGrossAmount(
  rawGrossAmount: string | number,
  expectedIdrAmount: number,
): boolean {
  const str = String(rawGrossAmount).trim();
  if (!/^\d+(?:\.\d{1,2})?$/.test(str)) {
    return false;
  }
  const numeric = Number(str);
  if (!Number.isFinite(numeric)) {
    return false;
  }
  return Math.round(numeric * 100) === Math.trunc(expectedIdrAmount) * 100;
}

export class MidtransClient implements IMidtransClient {
  public readonly isProduction: boolean;
  public readonly snapJsUrl: string;
  private readonly snapApiUrl: string;
  private readonly coreApiUrl: string;
  private readonly serverKey: string;
  private readonly clientKey: string;
  private readonly signatureSecretKey: string;
  private readonly fetchImpl: typeof fetch;

  constructor(
    env: Pick<
      PlatformEnvironment,
      | 'MIDTRANS_IS_PRODUCTION'
      | 'MIDTRANS_SERVER_KEY'
      | 'MIDTRANS_CLIENT_KEY'
      | 'MIDTRANS_SIGNATURE_SECRET_KEY'
    >,
    fetchImpl: typeof fetch = fetch,
  ) {
    this.isProduction = env.MIDTRANS_IS_PRODUCTION;
    this.snapJsUrl = this.isProduction ? MIDTRANS_PROD_SNAP_JS_URL : MIDTRANS_SANDBOX_SNAP_JS_URL;
    this.snapApiUrl = this.isProduction
      ? MIDTRANS_PROD_SNAP_API_URL
      : MIDTRANS_SANDBOX_SNAP_API_URL;
    this.coreApiUrl = this.isProduction
      ? MIDTRANS_PROD_CORE_API_URL
      : MIDTRANS_SANDBOX_CORE_API_URL;
    this.serverKey = env.MIDTRANS_SERVER_KEY.trim();
    this.clientKey = env.MIDTRANS_CLIENT_KEY.trim();
    this.signatureSecretKey = env.MIDTRANS_SIGNATURE_SECRET_KEY.trim();
    this.fetchImpl = fetchImpl;
  }

  public isConfigured(): boolean {
    return Boolean(this.serverKey && this.clientKey && this.signatureSecretKey);
  }

  private buildBasicAuthHeader(): string {
    if (!this.serverKey) {
      throw new MidtransApiError(
        503,
        'PAYMENT_GATEWAY_UNAVAILABLE',
        'Payment gateway is not currently configured.',
      );
    }
    return `Basic ${Buffer.from(`${this.serverKey}:`, 'utf8').toString('base64')}`;
  }

  private async requestJson(
    url: string,
    init: { method: 'GET' | 'POST'; body?: unknown },
  ): Promise<Record<string, unknown>> {
    const controller = new AbortController();
    const timer = setTimeout(() => controller.abort(), MIDTRANS_HTTP_TIMEOUT_MS);
    try {
      const response = await this.fetchImpl(url, {
        method: init.method,
        headers: {
          Accept: 'application/json',
          'Content-Type': 'application/json',
          Authorization: this.buildBasicAuthHeader(),
        },
        body: init.body !== undefined ? JSON.stringify(init.body) : undefined,
        signal: controller.signal,
      });

      const text = await response.text();
      let parsed: Record<string, unknown> = {};
      if (text.trim().length > 0) {
        try {
          parsed = JSON.parse(text) as Record<string, unknown>;
        } catch {
          parsed = {};
        }
      }

      if (!response.ok) {
        throw new MidtransApiError(
          response.status >= 500 ? 502 : response.status,
          'PAYMENT_PROVIDER_ERROR',
          'Payment provider request could not be completed.',
        );
      }

      return parsed;
    } catch (err) {
      if (err instanceof MidtransApiError) {
        throw err;
      }
      throw new MidtransApiError(
        502,
        'PAYMENT_PROVIDER_UNREACHABLE',
        'Unable to reach payment provider. Please try again shortly.',
      );
    } finally {
      clearTimeout(timer);
    }
  }

  public async createSnapTransaction(
    input: MidtransSnapCreateInput,
  ): Promise<MidtransSnapCreateResult> {
    const payload = {
      transaction_details: {
        order_id: input.orderId,
        gross_amount: input.grossAmountIdr,
      },
      item_details: [
        {
          id: input.packageId,
          price: input.grossAmountIdr,
          quantity: 1,
          name: input.packageName.slice(0, 50),
        },
      ],
      customer_details: {
        first_name: input.customerUsername.slice(0, 50),
        email: input.customerEmail,
      },
    };

    const data = await this.requestJson(this.snapApiUrl, {
      method: 'POST',
      body: payload,
    });

    const token = typeof data['token'] === 'string' ? data['token'].trim() : '';
    const redirectUrl =
      typeof data['redirect_url'] === 'string' ? data['redirect_url'].trim() : '';

    if (!token) {
      throw new MidtransApiError(
        502,
        'PAYMENT_PROVIDER_ERROR',
        'Payment provider returned an incomplete checkout response.',
      );
    }

    return { token, redirectUrl };
  }

  public async getTransactionStatus(orderId: string): Promise<MidtransCoreStatusResult> {
    const data = await this.requestJson(
      `${this.coreApiUrl}/${encodeURIComponent(orderId)}/status`,
      { method: 'GET' },
    );
    return this.parseCoreStatus(orderId, data);
  }

  public async expireTransaction(orderId: string): Promise<MidtransCoreStatusResult> {
    const data = await this.requestJson(
      `${this.coreApiUrl}/${encodeURIComponent(orderId)}/expire`,
      { method: 'POST' },
    );
    return this.parseCoreStatus(orderId, data);
  }

  private parseCoreStatus(
    fallbackOrderId: string,
    data: Record<string, unknown>,
  ): MidtransCoreStatusResult {
    return {
      orderId: typeof data['order_id'] === 'string' ? data['order_id'] : fallbackOrderId,
      statusCode: data['status_code'] !== undefined ? String(data['status_code']) : '',
      grossAmount: data['gross_amount'] !== undefined ? String(data['gross_amount']) : '',
      transactionStatus:
        typeof data['transaction_status'] === 'string'
          ? data['transaction_status'].trim().toLowerCase()
          : '',
      fraudStatus:
        typeof data['fraud_status'] === 'string'
          ? data['fraud_status'].trim().toLowerCase()
          : undefined,
      paymentType: typeof data['payment_type'] === 'string' ? data['payment_type'] : undefined,
      transactionId:
        typeof data['transaction_id'] === 'string' ? data['transaction_id'] : undefined,
      raw: data,
    };
  }
}
